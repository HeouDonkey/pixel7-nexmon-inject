// SPDX-License-Identifier: GPL-2.0
/*
 * nexmon_montx - native radiotap0 TX for the Pixel 7 Pro (BCM4389) Nexmon monitor mode.
 *
 * The stock bcmdhd4389 driver creates the radiotap0 monitor interface but its
 * ndo_start_xmit (dhd_monitor_start) only frees every frame, so nothing written to
 * radiotap0 ever reaches the firmware. This companion module does not touch the
 * driver: it follows the radiotap interface with a netdevice notifier and swaps the
 * netdev_ops of radiotap0 for a writable copy whose ndo_start_xmit validates the
 * frame (radiotap v0 header, optional 4-byte FCS, 802.11 management/data frame of
 * 10..1024 bytes), accounts it in the interface statistics and queues it to the
 * /dev/nexmon_tx misc device. A userspace relay (nexinject relay) reads the frames
 * and injects them on wlan0 through the nexmon NEX_INJECT_FRAME ioctl.
 *
 * The original netdev_ops are restored on NETDEV_UNREGISTER and on module removal,
 * so the stock driver never sees a foreign ndo_start_xmit after a reload.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/netdevice.h>
#include <linux/notifier.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/skbuff.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/uaccess.h>
#include <linux/ieee80211.h>
#include <linux/if_arp.h>
#include <linux/string.h>
#include <linux/rtnetlink.h>
#include <net/ieee80211_radiotap.h>
#include <net/net_namespace.h>

#define NEXMON_MONTX_NAME     "nexmon_montx"
#define NEXMON_TX_DEV         "nexmon_tx"
#define NEXMON_TX_QUEUE_LEN   64
#define NEXMON_RADIOTAP_MAX   128
#define NEXMON_FRAME_MIN      10
#define NEXMON_FRAME_MAX      1024
#define NEXMON_READ_MIN       (8 + NEXMON_RADIOTAP_MAX + NEXMON_FRAME_MAX)

static uint debug;
module_param(debug, uint, 0644);
MODULE_PARM_DESC(debug, "log hook activity and rejected frames");

MODULE_LICENSE("GPL");
MODULE_AUTHOR("pixel7-nexmon-inject");
MODULE_DESCRIPTION("Native radiotap0 TX relay for the Pixel 7 Pro BCM4389 Nexmon monitor mode");
MODULE_VERSION("2.0.0");

struct nexmon_tx_stats {
	unsigned long queued;
	unsigned long delivered;
	unsigned long tx_packets;
	unsigned long tx_bytes;
	unsigned long tx_dropped;
	unsigned long no_radiotap;
	unsigned long bad_fcs;
	unsigned long bad_frame;
	unsigned long overflow;
};

static struct {
	struct net_device *dev;                /* the hooked radiotap interface */
	const struct net_device_ops *orig_ops;
	struct net_device_ops *new_ops;
	bool hooked;
	spinlock_t q_lock;
	unsigned int q_head, q_count;
	struct sk_buff *queue[NEXMON_TX_QUEUE_LEN];
	wait_queue_head_t q_wq;
	struct nexmon_tx_stats stats;
} montx;

static bool nexmon_montx_accept(const struct sk_buff *skb, const unsigned char **frame,
				unsigned int *frame_len)
{
	const unsigned char *rt = skb->data;
	unsigned int present, it_len, flags_off, len;

	if (unlikely(skb_is_nonlinear(skb)))
		return false;
	if (unlikely(skb->len < 8 + NEXMON_FRAME_MIN))
		return false;
	present = rt[4] | (rt[5] << 8) | (rt[6] << 16) | ((unsigned int)rt[7] << 24);
	it_len = rt[2] | (rt[3] << 8);
	if (unlikely(rt[0] != 0 || (present & 0xe0000000) || it_len < 8 ||
		     it_len > NEXMON_RADIOTAP_MAX || it_len + NEXMON_FRAME_MIN > skb->len)) {
		montx.stats.no_radiotap++;
		return false;
	}
	/* TSFT (bit 0, u64) is the only field that can precede FLAGS (bit 1, u8) */
	flags_off = (present & (1U << IEEE80211_RADIOTAP_TSFT)) ? 16 : 8;
	len = skb->len - it_len;
	if ((present & (1U << IEEE80211_RADIOTAP_FLAGS)) &&
	    (rt[flags_off] & IEEE80211_RADIOTAP_F_FCS)) {
		if (unlikely(len < 4)) {
			montx.stats.bad_fcs++;
			return false;
		}
		len -= 4;
	}
	if (unlikely(len < NEXMON_FRAME_MIN || len > NEXMON_FRAME_MAX)) {
		montx.stats.bad_frame++;
		return false;
	}
	*frame = rt + it_len;
	*frame_len = len;
	return true;
}

static netdev_tx_t nexmon_montx_start_xmit(struct sk_buff *skb, struct net_device *dev)
{
	const unsigned char *frame;
	unsigned int frame_len, type;
	unsigned long flags;

	if (!nexmon_montx_accept(skb, &frame, &frame_len))
		goto drop;
	type = (frame[0] >> 2) & 3;
	if (type != IEEE80211_FTYPE_MGMT && type != IEEE80211_FTYPE_DATA) {
		montx.stats.bad_frame++;
		goto drop;
	}
	skb_trim(skb, frame - skb->data + frame_len);

	spin_lock_irqsave(&montx.q_lock, flags);
	if (montx.q_count >= NEXMON_TX_QUEUE_LEN) {
		spin_unlock_irqrestore(&montx.q_lock, flags);
		montx.stats.overflow++;
		goto drop;
	}
	montx.queue[(montx.q_head + montx.q_count) % NEXMON_TX_QUEUE_LEN] = skb;
	montx.q_count++;
	spin_unlock_irqrestore(&montx.q_lock, flags);

	montx.stats.tx_packets++;
	montx.stats.tx_bytes += skb->len;
	montx.stats.queued++;
	if (debug && montx.stats.queued <= 8)
		pr_info(NEXMON_MONTX_NAME ": queued frame %lu (%u bytes radiotap+%u)\n",
			montx.stats.queued, skb->len, frame_len);
	wake_up_interruptible(&montx.q_wq);
	return NETDEV_TX_OK;

drop:
	montx.stats.tx_dropped++;
	consume_skb(skb);
	return NETDEV_TX_OK;
}

/* The stock driver reports its own statistics through ndo_get_stats (ndo_start_xmit frames were
 * never accounted, they were dropped silently). Start from that accounting and add the frames
 * handed to the relay, so `ip -s link show radiotap0` reflects native TX. */
static void nexmon_montx_get_stats64(struct net_device *dev, struct rtnl_link_stats64 *stats)
{
	if (montx.orig_ops && montx.orig_ops->ndo_get_stats64)
		montx.orig_ops->ndo_get_stats64(dev, stats);
	else if (montx.orig_ops && montx.orig_ops->ndo_get_stats)
		netdev_stats_to_stats64(stats, montx.orig_ops->ndo_get_stats(dev));
	else
		netdev_stats_to_stats64(stats, &dev->stats);
	stats->tx_packets += montx.stats.tx_packets;
	stats->tx_bytes += montx.stats.tx_bytes;
	stats->tx_dropped += montx.stats.tx_dropped;
}

static struct sk_buff *nexmon_tx_dequeue(void)
{
	struct sk_buff *skb;
	unsigned long flags;

	spin_lock_irqsave(&montx.q_lock, flags);
	if (!montx.q_count) {
		spin_unlock_irqrestore(&montx.q_lock, flags);
		return NULL;
	}
	skb = montx.queue[montx.q_head];
	montx.q_head = (montx.q_head + 1) % NEXMON_TX_QUEUE_LEN;
	montx.q_count--;
	spin_unlock_irqrestore(&montx.q_lock, flags);
	return skb;
}

static ssize_t nexmon_tx_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
	DECLARE_WAITQUEUE(wait, current);
	struct sk_buff *skb;
	size_t len;
	int ret;

	for (;;) {
		skb = nexmon_tx_dequeue();
		if (skb)
			break;
		if (file->f_flags & O_NONBLOCK)
			return -EAGAIN;
		add_wait_queue(&montx.q_wq, &wait);
		set_current_state(TASK_INTERRUPTIBLE);
		if (!montx.q_count)
			schedule();
		set_current_state(TASK_RUNNING);
		remove_wait_queue(&montx.q_wq, &wait);
		if (signal_pending(current))
			return -ERESTARTSYS;
	}
	len = skb->len;
	ret = 0;
	if (count < len) {
		pr_warn_once(NEXMON_MONTX_NAME ": read buffer of %zu bytes is too small, use >= %u\n",
			     count, NEXMON_READ_MIN);
		ret = -EMSGSIZE;
	} else if (copy_to_user(buf, skb->data, len)) {
		ret = -EFAULT;
	} else {
		ret = len;
		montx.stats.delivered++;
	}
	consume_skb(skb);
	return ret;
}

static __poll_t nexmon_tx_poll(struct file *file, poll_table *wait)
{
	__poll_t mask = 0;

	poll_wait(file, &montx.q_wq, wait);
	if (READ_ONCE(montx.q_count))
		mask = EPOLLIN | EPOLLRDNORM;
	return mask;
}

static const struct file_operations nexmon_tx_fops = {
	.owner = THIS_MODULE,
	.read = nexmon_tx_read,
	.poll = nexmon_tx_poll,
	.llseek = no_llseek,
};

static struct miscdevice nexmon_tx_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = NEXMON_TX_DEV,
	.fops = &nexmon_tx_fops,
	.mode = 0660,
};

/* Called with rtnl held (notifier chain or module init/exit). */
static int nexmon_montx_hook(struct net_device *dev)
{
	struct net_device_ops *ops;

	if (montx.hooked)
		return montx.dev == dev ? 0 : -EBUSY;
	if (!dev->netdev_ops || !dev->netdev_ops->ndo_start_xmit)
		return -EINVAL;
	ops = kmalloc(sizeof(*ops), GFP_KERNEL);
	if (!ops)
		return -ENOMEM;
	memcpy(ops, dev->netdev_ops, sizeof(*ops));
	ops->ndo_start_xmit = nexmon_montx_start_xmit;
	ops->ndo_get_stats64 = nexmon_montx_get_stats64;
	ops->ndo_get_stats = NULL;
	montx.orig_ops = dev->netdev_ops;
	montx.new_ops = ops;
	montx.dev = dev;
	dev->netdev_ops = ops;
	montx.hooked = true;
	pr_info(NEXMON_MONTX_NAME ": %s ndo_start_xmit hooked\n", dev->name);
	return 0;
}

/* Called with rtnl held. */
static void nexmon_montx_unhook(void)
{
	if (!montx.hooked)
		return;
	montx.dev->netdev_ops = montx.orig_ops;
	synchronize_rcu();
	pr_info(NEXMON_MONTX_NAME ": %s ndo_start_xmit restored\n", montx.dev->name);
	kfree(montx.new_ops);
	montx.new_ops = NULL;
	montx.orig_ops = NULL;
	montx.dev = NULL;
	montx.hooked = false;
}

static int nexmon_montx_notifier(struct notifier_block *nb, unsigned long event, void *ptr)
{
	struct net_device *dev = netdev_notifier_info_to_dev(ptr);

	if (dev->type != ARPHRD_IEEE80211_RADIOTAP || strncmp(dev->name, "radiotap", 8))
		return NOTIFY_DONE;
	switch (event) {
	case NETDEV_REGISTER:
		nexmon_montx_hook(dev);
		break;
	case NETDEV_UNREGISTER:
		if (montx.dev == dev)
			nexmon_montx_unhook();
		break;
	}
	return NOTIFY_DONE;
}

static struct notifier_block nexmon_montx_net_nb = {
	.notifier_call = nexmon_montx_notifier,
};

static void nexmon_tx_purge(void)
{
	struct sk_buff *skb;
	unsigned long flags;

	for (;;) {
		spin_lock_irqsave(&montx.q_lock, flags);
		if (!montx.q_count) {
			spin_unlock_irqrestore(&montx.q_lock, flags);
			return;
		}
		skb = montx.queue[montx.q_head];
		montx.q_head = (montx.q_head + 1) % NEXMON_TX_QUEUE_LEN;
		montx.q_count--;
		spin_unlock_irqrestore(&montx.q_lock, flags);
		consume_skb(skb);
	}
}

static int __init nexmon_montx_init(void)
{
	int ret;

	spin_lock_init(&montx.q_lock);
	init_waitqueue_head(&montx.q_wq);
	ret = misc_register(&nexmon_tx_misc);
	if (ret)
		return ret;
	/* register_netdevice_notifier() takes rtnl itself and replays NETDEV_REGISTER for every
	 * existing netdev, so an already present radiotap0 is hooked here. */
	ret = register_netdevice_notifier(&nexmon_montx_net_nb);
	if (ret) {
		misc_deregister(&nexmon_tx_misc);
		return ret;
	}
	pr_info(NEXMON_MONTX_NAME ": loaded (/dev/%s, queue %u)\n", NEXMON_TX_DEV,
		NEXMON_TX_QUEUE_LEN);
	return 0;
}

static void __exit nexmon_montx_exit(void)
{
	/* unregistering takes rtnl itself but does not call the notifier, so a still hooked
	 * radiotap0 is restored explicitly afterwards */
	unregister_netdevice_notifier(&nexmon_montx_net_nb);
	rtnl_lock();
	nexmon_montx_unhook();
	rtnl_unlock();
	misc_deregister(&nexmon_tx_misc);
	nexmon_tx_purge();
	pr_info(NEXMON_MONTX_NAME ": unloaded\n");
}

module_init(nexmon_montx_init);
module_exit(nexmon_montx_exit);
