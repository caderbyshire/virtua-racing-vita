.syntax unified
.thumb
.fpu neon
.text
.align 2
.global coro_switch
.thumb_func
coro_switch:
    push {r4-r11, lr}
    vmrs r2, fpscr
    push {r2}
    vpush {d8-d15}
    str sp, [r0]
    ldr sp, [r1]
    vpop {d8-d15}
    pop {r2}
    vmsr fpscr, r2
    pop {r4-r11, pc}

.global vr_coro_start
.thumb_func
vr_coro_start:
    mov r0, r5
    blx r4
    udf #0
