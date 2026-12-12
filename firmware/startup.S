.syntax unified
.cpu cortex-m4
.thumb

.section .vectors,"a",%progbits
.balign 512
.word _stack_top, Reset_Handler
.rept 5
.word appFault
.endr
.word 0, 0, 0, 0
.word vPortSVCHandler, appFault, 0, xPortPendSVHandler, xPortSysTickHandler
.rept 11
.word appFault
.endr
.word DMA1_Stream0_IRQHandler
.rept 11
.word appFault
.endr
.word EXTI9_5_IRQHandler
.rept 61
.word appFault
.endr
.section .text.Reset_Handler,"ax",%progbits
.global Reset_Handler
.type Reset_Handler,%function
.thumb_func
Reset_Handler:
    ldr r0, =0xE000ED08
    ldr r1, =0x08000000
    str r1, [r0]
    dsb
    isb

    ldr r0, =_data_start
    ldr r1, =_data_end
    ldr r2, =_data_load
1:  cmp r0, r1
    bhs 2f
    ldr r3, [r2], #4
    str r3, [r0], #4
    b 1b

2:  ldr r0, =_bss_start
    ldr r1, =_bss_end
    movs r2, #0
3:  cmp r0, r1
    bhs 4f
    str r2, [r0], #4
    b 3b

4:  bl appMain
    b appFault
.size Reset_Handler, .-Reset_Handler
