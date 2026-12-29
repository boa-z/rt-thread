/*
 * Copyright (c) 2006-2025, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2018-10-02     Bernard      The first version
 * 2018-12-27     Jesven       Add SMP schedule
 * 2021-02-02     lizhirui     Add userspace support
 * 2021-12-24     JasonHu      Add user setting save/restore
 * 2022-10-22     Shell        Support kernel mode RVV;
 *                             Rewrite trap handling routine
 * 2025-04-20     GuEe-GUI     Support SMP
 */

#include <asm.h>
#include <csr.h>

    .section ".text","ax"
    .align 6
START_POINT(system_vectors)
#ifdef ARCH_RISCV_USING_IRQ_STACK
    /* The frame stays on the interrupted stack. Once s0 and s1 have been
     * saved, take the per-hart stack top directly from xscratch. A nested
     * trap finds zero and continues below the current IRQ stack frame. */
    SAVE_ALL
    mv      s0, sp
    csrrw   s1, CSR_SCRATCH, zero
    beqz    s1, _context_saved
    mv      sp, s1
#else
    /* Distingush exception from kernel or user */
    csrrw   sp, CSR_SCRATCH, sp
    bnez    sp, _save_context

    /*
     * BE REALLY careful with xscratch,
     * if it's wrong, we could looping here forever
     * or accessing random memory and seeing things totally
     * messy after a long time and don't even know why
     */
_from_kernel:
    csrr    sp, CSR_SCRATCH
    j       _save_context

_save_context:
    SAVE_ALL

    /* Clear xscratch to say 'now in kernel mode' */
    csrw    CSR_SCRATCH, zero
#endif /* ARCH_RISCV_USING_IRQ_STACK */

_context_saved:
    LOAD_GLOBAL_POINTER

    /* Now we are ready to enter interrupt / excepiton handler */
#ifdef RT_USING_SMART
_distinguish_syscall:
    csrr    t0, CSR_CAUSE
    li      t1, EXC_SYSCALL
    bne     t0, t1, _handle_interrupt_and_exception

    call    syscall_entry
    /* Syscall never return here */
#endif /* RT_USING_SMART */

_handle_interrupt_and_exception:
    mv      a0, sp
#ifdef ARCH_RISCV_USING_IRQ_STACK
    mv      a0, s0
#endif
    call    rt_hw_trap

_interrupt_exit:
#ifdef ARCH_RISCV_USING_IRQ_STACK
    mv      sp, s0
    csrw    CSR_SCRATCH, s1
#ifndef RT_USING_SMP
    /* Only the outermost frame belongs to the interrupted thread. */
    beqz    s1, _resume_execution
#endif
#endif
#ifdef RT_USING_SMP
    mv      a0, sp
    call    rt_scheduler_do_irq_switch
#else
    la      t0, rt_thread_switch_interrupt_flag
    lw      t1, 0(t0)
    beqz    t1, _resume_execution
    sw      zero, 0(t0)

_context_switch:
    la      t0, rt_interrupt_from_thread
    REG_L   a0, 0(t0)
    la      t0, rt_interrupt_to_thread
    REG_L   a1, 0(t0)
    csrr    t0, CSR_STATUS
    andi    t0, t0, ~SR_PIE
    csrw    CSR_STATUS, t0
    jal     rt_hw_context_switch
#endif /* RT_USING_SMP */

_resume_execution:
.globl rt_hw_resume_interrupt
rt_hw_resume_interrupt:
#ifdef RT_USING_SMART
    REG_L   t0, FRAME_OFF_XSTATUS(sp)
    andi    t0, t0, SR_PP
    bnez    t0, rt_hw_resume_kernel
    call    arch_ret_to_user
#endif /* RT_USING_SMART */

    j       rt_hw_resume_kernel
START_POINT_END(system_vectors)

.globl rt_hw_resume_kernel
rt_hw_resume_kernel:
    RESTORE_ALL
#ifndef ARCH_RISCV_USING_IRQ_STACK
    csrw    CSR_SCRATCH, zero
#endif
    XRET

    .align 2
    .weak fast_irq_vectors
START_POINT(fast_irq_vectors)
    j   system_vectors
START_POINT_END(fast_irq_vectors)
