; The replay thunk (replay.cpp says what it is for).
;
; In: r11 = the function's Entry (its original at +0); everything else as
; the function's caller left it. rax and r11 carry nothing between functions
; in the title's calling convention. On a recording thread (the flag byte 1)
; it jumps to the function; elsewhere it calls it once per added slot
; (vicious_replay_pass sets the thread's bytes for each), then once more as
; the title called it, and returns that last run's rax and xmm0. Each run
; gets rcx, rdx, r8, r9, r10, xmm0 to xmm3 and eight stack arguments afresh.

EXTERN vicious_replay_tls_slot:QWORD
EXTERN vicious_replay_flag_at:QWORD
EXTERN vicious_replay_begin:PROC
EXTERN vicious_replay_pass:PROC
EXTERN vicious_replay_restore:PROC
EXTERN vicious_replay_end:PROC

; One run of the function at [rbx] with the arguments the thunk saved.
RUN_ONCE MACRO
        lea rsi, [rbp + 30h]
        lea rdi, [rsp + 20h]
        mov ecx, 8
        rep movsq
        mov rcx, [rsp + 80h]
        mov rdx, [rsp + 88h]
        mov r8, [rsp + 90h]
        mov r9, [rsp + 98h]
        mov r10, [rsp + 0A0h]
        movaps xmm0, [rsp + 0B0h]
        movaps xmm1, [rsp + 0C0h]
        movaps xmm2, [rsp + 0D0h]
        movaps xmm3, [rsp + 0E0h]
        call qword ptr [rbx]
ENDM

.CODE

vicious_replay_thunk PROC FRAME
        mov rax, qword ptr gs:[58h]
        add rax, vicious_replay_tls_slot
        mov rax, [rax]
        add rax, vicious_replay_flag_at
        cmp byte ptr [rax], 0
        je slow
        jmp qword ptr [r11]
slow:
        push rbp
        .pushreg rbp
        mov rbp, rsp
        .setframe rbp, 0
        push rbx
        .pushreg rbx
        push rsi
        .pushreg rsi
        push rdi
        .pushreg rdi
        push r12
        .pushreg r12
        sub rsp, 100h
        .allocstack 100h
        .endprolog
        mov [rsp + 80h], rcx
        mov [rsp + 88h], rdx
        mov [rsp + 90h], r8
        mov [rsp + 98h], r9
        mov [rsp + 0A0h], r10
        movaps [rsp + 0B0h], xmm0
        movaps [rsp + 0C0h], xmm1
        movaps [rsp + 0D0h], xmm2
        movaps [rsp + 0E0h], xmm3
        mov rbx, r11
        mov rcx, rbx
        call vicious_replay_begin
        mov r12d, eax
again:
        test r12d, r12d
        jz last
        mov rcx, rbx
        mov edx, r12d
        call vicious_replay_pass
        RUN_ONCE
        dec r12d
        jmp again
last:
        mov rcx, rbx
        call vicious_replay_restore
        RUN_ONCE
        mov [rsp + 0A8h], rax
        movaps [rsp + 0F0h], xmm0
        mov rcx, rbx
        call vicious_replay_end
        mov rax, [rsp + 0A8h]
        movaps xmm0, [rsp + 0F0h]
        add rsp, 100h
        pop r12
        pop rdi
        pop rsi
        pop rbx
        pop rbp
        ret
vicious_replay_thunk ENDP

END
