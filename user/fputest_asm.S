
.globl fpu_context_test
fpu_context_test:
    # a0 = 0 for parent, 1 for child

    beqz a0, parent_values

child_values:
    # Child: F0 = 9.5, F10 = 10.0
    li t0, 0x4023000000000000
    fmv.d.x f0, t0

    li t0, 0x4024000000000000
    fmv.d.x f10, t0
    j start_loop

parent_values:
    # Parent: F0 = 1.25, F10 = 2.375
    li t0, 0x3ff4000000000000
    fmv.d.x f0, t0

    li t0, 0x4003000000000000
    fmv.d.x f10, t0

start_loop:
    # Integer-only loop. No function calls or FP instructions here.
    # Timer interrupts can occur while F0 and F10 remain loaded.
    li t2, 10000000

busy_loop:
    addi t2, t2, -1
    bnez t2, busy_loop

    # Verify F0.
    fmv.x.d t0, f0
    beqz a0, check_parent_f0

    li t1, 0x4023000000000000
    bne t0, t1, failed

    # Verify child F10.
    fmv.x.d t0, f10
    li t1, 0x4024000000000000
    bne t0, t1, failed
    j passed

check_parent_f0:
    li t1, 0x3ff4000000000000
    bne t0, t1, failed

    # Verify parent F10.
    fmv.x.d t0, f10
    li t1, 0x4003000000000000
    bne t0, t1, failed

passed:
    li a0, 1
    ret

failed:
    li a0, 0
    ret
