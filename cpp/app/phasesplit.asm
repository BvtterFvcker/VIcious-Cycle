; The cut routines of the split render phases (phasesplit.cpp says where
; each is called and what it is for).
;
; Each stands in for one `call` in the phase's code. It asks its function
; (vicious_app_split_at_*) whether this thread's part goes on somewhere else:
; 0, and it goes on to the call's own target with every argument register as
; it was; an address, and the call's return address is dropped and the part
; goes on there, in the same function at the same stack depth.

EXTERN vicious_app_split_at_3f:PROC
EXTERN vicious_app_split_at_5120:PROC
EXTERN vicious_app_split_at_49:PROC
EXTERN vicious_app_split_at_63b4:PROC
EXTERN vicious_app_split_at_675c:PROC
EXTERN vicious_app_split_at_6a9c:PROC
EXTERN vicious_app_split_p11_at_58:PROC
EXTERN vicious_app_split_p11_at_6d:PROC
EXTERN vicious_app_split_marker:QWORD
EXTERN vicious_app_split_depth_view:QWORD
EXTERN vicious_app_split_target_lock:QWORD
EXTERN vicious_app_split_after_lights:QWORD
EXTERN vicious_app_split_set_viewport:QWORD
EXTERN vicious_app_split_light_viewport:PROC

.code

; `decide` with no argument, or with rdi (the phase's object) when `with_this`
; is 1; `original` the call's own target.
CUT MACRO name, decide, original, with_this
        LOCAL elsewhere
name PROC
        push rcx
        push rdx
        push r8
        push r9
        sub rsp, 28h
IF with_this
        mov rcx, rdi
ENDIF
        call decide
        add rsp, 28h
        pop r9
        pop r8
        pop rdx
        pop rcx
        test rax, rax
        jnz elsewhere
        jmp qword ptr [original]
elsewhere:
        add rsp, 8
        jmp rax
name ENDP
ENDM

; The lighting phase's first cut: as CUT, `decide` with the address of the value
; rdi takes where it sends the part on (rbx, the phase's object, as it stands).
vicious_split_at_3f PROC
        push rcx
        push rdx
        push r8
        push r9
        sub rsp, 28h
        mov qword ptr [rsp + 20h], rbx
        lea rcx, [rsp + 20h]
        call vicious_app_split_at_3f
        mov r10, qword ptr [rsp + 20h]
        add rsp, 28h
        pop r9
        pop r8
        pop rdx
        pop rcx
        test rax, rax
        jnz elsewhere
        jmp qword ptr [vicious_app_split_marker]
elsewhere:
        add rsp, 8
        mov rdi, r10
        jmp rax
vicious_split_at_3f ENDP

; The lighting phase's viewport (the call at title+0x15b4b3a): a part is given
; its own copy, in rcx for the title's function and in the caller's slot at
; its rsp + 98h, which its later passes read.
vicious_split_light_viewport PROC
        push rcx
        sub rsp, 20h
        call vicious_app_split_light_viewport
        add rsp, 20h
        pop rcx
        test rax, rax
        jz kept
        mov rcx, rax
        mov qword ptr [rsp + 0A0h], rax
kept:
        jmp qword ptr [vicious_app_split_set_viewport]
vicious_split_light_viewport ENDP

CUT vicious_split_at_5120, vicious_app_split_at_5120, vicious_app_split_depth_view, 0
CUT vicious_split_at_49, vicious_app_split_at_49, vicious_app_split_marker, 0
CUT vicious_split_at_63b4, vicious_app_split_at_63b4, vicious_app_split_target_lock, 0
CUT vicious_split_at_675c, vicious_app_split_at_675c, vicious_app_split_after_lights, 0
CUT vicious_split_at_6a9c, vicious_app_split_at_6a9c, vicious_app_split_target_lock, 0
CUT vicious_split_p11_at_58, vicious_app_split_p11_at_58, vicious_app_split_marker, 1
CUT vicious_split_p11_at_6d, vicious_app_split_p11_at_6d, vicious_app_split_marker, 0

END
