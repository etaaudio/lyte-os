import os
h=os.path.expanduser('~/linux-virt/drivers/usb/host/')
def s(p,a,b):
    t=open(h+p).read(); assert t.count(a)==1,(p,a,t.count(a)); open(h+p,'w').write(t.replace(a,b))
# QEMU ignores the chip's limit on interrupts: keep to it here. lyte_old: without the fix
s('xhci-ring.c','	irqreturn_t ret = IRQ_HANDLED;\n	u32 status;\n','	irqreturn_t ret = IRQ_HANDLED;\n	u32 status;\n	static u64 last;\n	u64 gap = (readl(&xhci->interrupters[0]->ir_set->imod) & 0xffff) * 250ull;\n	while (ktime_get_ns() - last < gap)\n		cpu_relax();\n	last = ktime_get_ns();\n')
s('xhci-ring.c','static u64 lyte_polled, ','static bool lyte_old;\nmodule_param(lyte_old, bool, 0444);\nstatic u64 lyte_polled, ')
s('xhci-ring.c','if (!READ_ONCE(lyte_report) && !lyte_prompt) {','if (!lyte_old && !READ_ONCE(lyte_report) && !lyte_prompt) {')
s('xhci-ring.c','	last = ktime_get_ns();\n','''	last = ktime_get_ns();
	{
		static u64 t0; static uint n;
		union xhci_trb *e = xhci->interrupters[0]->event_ring->dequeue;
		n++;
		static u32 h[8][4]; static uint hi;
		{ int j; for (j = 0; j < 4; j++) h[hi & 7][j] = le32_to_cpu(e->generic.field[j]); hi++; }
		if (n > 6000) {
			int j;
			for (j = 0; j < 8; j++)
				pr_emerg("H %08x %08x %08x %08x\\n", h[(hi + j) & 7][0], h[(hi + j) & 7][1], h[(hi + j) & 7][2], h[(hi + j) & 7][3]);
			panic("storm: sts %x iman %x portsc %x cycle %u state %x", readl(&xhci->op_regs->status), readl(&xhci->interrupters[0]->ir_set->iman), readl(&xhci->hw_ports[0].port_reg->portsc), xhci->interrupters[0]->event_ring->cycle_state, xhci->xhc_state);
		}
		if (last - t0 > NSEC_PER_SEC) {
			pr_warn("ISR %u in 1 s: sts %x iman %x event %08x %08x %08x %08x cycle %u erdp %llx deq %llx\\n", n, readl(&xhci->op_regs->status), readl(&xhci->interrupters[0]->ir_set->iman),
				le32_to_cpu(e->generic.field[0]), le32_to_cpu(e->generic.field[1]), le32_to_cpu(e->generic.field[2]), le32_to_cpu(e->generic.field[3]), xhci->interrupters[0]->event_ring->cycle_state,
				xhci_read_64(xhci, &xhci->interrupters[0]->ir_set->erst_dequeue), (u64)xhci_trb_virt_to_dma(xhci->interrupters[0]->event_ring->deq_seg, e));
			t0 = last; n = 0;
		}
	}
''')

s('xhci-ring.c','static bool lyte_busy;','static bool lyte_race;\nmodule_param(lyte_race, bool, 0444);\nstatic bool lyte_busy;')
s('xhci-ring.c','	if (lyte_busy)\n','	if (lyte_busy && !lyte_race)\n')
