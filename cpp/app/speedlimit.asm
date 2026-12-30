; The speed limiter's gate (speedlimit.cpp): stands in for the call of a lookup
; whose answer the title drops, in the function that turns the pedals into the
; car's gas and brake. rsi: the driver's state, rdi: the car's controls, xmm7
; and xmm6: the gas and the brake as pressed. It goes on where the answer says,
; at the same stack depth, with rcx the controls as the code there takes them.

EXTERN vicious_app_speedlimit_gate:PROC

.code

vicious_speedlimit_gate PROC
        sub rsp, 28h
        mov rcx, rsi
        mov rdx, rdi
        vmovaps xmm2, xmm7
        vmovaps xmm3, xmm6
        call vicious_app_speedlimit_gate
        add rsp, 28h
        mov rcx, rdi
        add rsp, 8
        jmp rax
vicious_speedlimit_gate ENDP

END
