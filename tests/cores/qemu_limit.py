"""qemu_limit.py <drivers/usb/host/xhci-ring.c>: only for the emulator. QEMU ignores the USB chip's limit on interrupts, so a sleeping player would be
woken every millisecond, not as on a Pi. This keeps to the limit: a report that comes too early waits for a timer. SPDX-License-Identifier: MIT"""
import sys
p = sys.argv[1]
t = open(p).read()
def put(old, new):
    global t
    if t.count(old) != 1: sys.exit(f"{t.count(old)} times in xhci-ring.c, not once: {old}")
    t = t.replace(old, new)
put('irqreturn_t xhci_irq(struct usb_hcd *hcd)\n', '''static u64 lyte_last;
static struct xhci_hcd *lyte_late_xhci;
static enum hrtimer_restart lyte_late(struct hrtimer *t)
{
	struct xhci_hcd *xhci = lyte_late_xhci;

	spin_lock(&xhci->lock);
	lyte_last = ktime_get_ns();
	xhci_handle_events(xhci, xhci->interrupters[0], false);
	spin_unlock(&xhci->lock);
	return HRTIMER_NORESTART;
}

irqreturn_t xhci_irq(struct usb_hcd *hcd)
''')
put('''	/* This is the handler of the primary interrupter */
''', '''	{
		static struct hrtimer late;
		u64 gap = (readl(&xhci->interrupters[0]->ir_set->imod) & 0xffff) * 250ull, now = ktime_get_ns();

		if (!lyte_late_xhci) {
			lyte_late_xhci = xhci;
			hrtimer_setup(&late, lyte_late, CLOCK_MONOTONIC, HRTIMER_MODE_ABS_HARD);
		}
		if (gap >= NSEC_PER_MSEC && now - lyte_last < gap) {	/* QEMU sends no other until this one is dealt with */
			hrtimer_start(&late, ns_to_ktime(lyte_last + gap), HRTIMER_MODE_ABS_HARD);
			goto out;
		}
		lyte_last = now;
	}
	/* This is the handler of the primary interrupter */
''')
open(p, "w").write(t)
