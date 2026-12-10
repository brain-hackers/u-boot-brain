#include <common.h>
#include <linux/delay.h>
#include <asm/io.h>
#include <asm/arch/clock.h>
#include <asm/arch/imx-regs.h>

void mxs_set_divcpu(uint8_t clkdiv) {
	struct mxs_clkctrl_regs *clkctrl_regs =
		(struct mxs_clkctrl_regs *)MXS_CLKCTRL_BASE;
	uint32_t clkctrl;
	clkctrl = readl(&clkctrl_regs->hw_clkctrl_cpu);
	clkctrl &= ~0x3F;
	clkctrl |= (clkdiv & 0x3F);
	writel(clkctrl, &clkctrl_regs->hw_clkctrl_cpu);
}

#define VDDD_TRG_1550MV	30	/* 800 mV + 30 * 25 mV, needed for 454 MHz */

static void mxs_wait_clear(uint32_t *reg, uint32_t mask)
{
	int timeout = 100000;

	while ((readl(reg) & mask) && --timeout)
		udelay(1);
}

/*
 * Run the CPU at its rated 454 MHz: VDDD to 1.55 V, HCLK = CPU / 3
 * (151 MHz), ref_cpu = 480 * 18 / 19 MHz and DIV_CPU = 1, switching
 * the CPU to the crystal while ref_cpu changes (as the SPL does).
 * ref_emi, the DRAM clock, is not touched.
 */
void mxs_set_cpu_454mhz(void)
{
	struct mxs_clkctrl_regs *clkctrl_regs =
		(struct mxs_clkctrl_regs *)MXS_CLKCTRL_BASE;
	struct mxs_power_regs *power_regs =
		(struct mxs_power_regs *)MXS_POWER_BASE;
	uint32_t before = mxc_get_clock(MXC_ARM_CLK);
	uint32_t trg;

	/* Step VDDD up, 25 mV at a time, before raising the clock */
	trg = readl(&power_regs->hw_power_vdddctrl) & POWER_VDDDCTRL_TRG_MASK;
	while (trg < VDDD_TRG_1550MV) {
		trg++;
		clrsetbits_le32(&power_regs->hw_power_vdddctrl,
				POWER_VDDDCTRL_TRG_MASK, trg);
		udelay(1000);
	}
	/* Let the DC-DC settle at the new target */
	for (int i = 0; i < 100 && !(readl(&power_regs->hw_power_sts) &
				     POWER_STS_DC_OK); i++)
		udelay(100);

	/* HCLK = CPU / 3 */
	mxs_wait_clear(&clkctrl_regs->hw_clkctrl_hbus, CLKCTRL_HBUS_ASM_BUSY);
	clrsetbits_le32(&clkctrl_regs->hw_clkctrl_hbus,
			CLKCTRL_HBUS_DIV_MASK | CLKCTRL_HBUS_DIV_FRAC_EN, 3);
	mxs_wait_clear(&clkctrl_regs->hw_clkctrl_hbus, CLKCTRL_HBUS_ASM_BUSY);

	/* CPU on the crystal while ref_cpu changes */
	writel(CLKCTRL_CLKSEQ_BYPASS_CPU, &clkctrl_regs->hw_clkctrl_clkseq_set);

	/* ref_cpu = 480 MHz * 18 / 19, ungated */
	writeb(19 & CLKCTRL_FRAC_FRAC_MASK,
	       &clkctrl_regs->hw_clkctrl_frac0[CLKCTRL_FRAC0_CPU]);

	/* cpu_pll = ref_cpu / 1 */
	clrsetbits_le32(&clkctrl_regs->hw_clkctrl_cpu,
			CLKCTRL_CPU_DIV_CPU_MASK | CLKCTRL_CPU_DIV_CPU_FRAC_EN, 1);
	mxs_wait_clear(&clkctrl_regs->hw_clkctrl_cpu, CLKCTRL_CPU_BUSY_REF_CPU);

	writel(CLKCTRL_CLKSEQ_BYPASS_CPU, &clkctrl_regs->hw_clkctrl_clkseq_clr);
	udelay(1000);

	printf("brain: CPU %u MHz -> %u MHz, HCLK %u MHz, VDDD %u mV\n",
	       before / 1000000, mxc_get_clock(MXC_ARM_CLK) / 1000000,
	       mxc_get_clock(MXC_AHB_CLK) / 1000000, 800 + trg * 25);
}
