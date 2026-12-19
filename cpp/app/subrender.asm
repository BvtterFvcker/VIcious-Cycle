; The recording threads' register routines (subrender.cpp says what they are
; for).
;
; One routine for each of the six instructions of the texture state records'
; queue slots (track_slots), called in its place: the instruction itself for
; a slot below five, else the same on the cell vicious_app_track_cell_of
; gives. vicious_track_cell takes the record, the slot and the kind on the
; stack, returns the cell in rax and keeps every other register and the
; flags; the two that clear keep the flags themselves, the others stand
; before a `test` or a `cmp`. The two shadow-view routines load a shadow
; map's view for the build's five threads as the title does, and an added
; thread's from vicious_app_shadow_view_of.

EXTERN vicious_app_track_cell_of:PROC
EXTERN vicious_app_shadow_view_of:PROC

.code

; Saves what a call may change but rax, calls `callee` with the three stack
; arguments above the return address (rcx the farthest), and restores.
SAVED_CALL MACRO callee
        pushfq
        push rbp
        mov rbp, rsp
        push rcx
        push rdx
        push r8
        push r9
        push r10
        push r11
        lea rsp, [rsp - 80h]
        and rsp, -16
        movups xmmword ptr [rsp + 20h], xmm0
        movups xmmword ptr [rsp + 30h], xmm1
        movups xmmword ptr [rsp + 40h], xmm2
        movups xmmword ptr [rsp + 50h], xmm3
        movups xmmword ptr [rsp + 60h], xmm4
        movups xmmword ptr [rsp + 70h], xmm5
        mov rcx, qword ptr [rbp + 40]
        mov rdx, qword ptr [rbp + 32]
        mov r8, qword ptr [rbp + 24]
        call callee
        movups xmm0, xmmword ptr [rsp + 20h]
        movups xmm1, xmmword ptr [rsp + 30h]
        movups xmm2, xmmword ptr [rsp + 40h]
        movups xmm3, xmmword ptr [rsp + 50h]
        movups xmm4, xmmword ptr [rsp + 60h]
        movups xmm5, xmmword ptr [rsp + 70h]
        lea rsp, [rbp - 48]
        pop r11
        pop r10
        pop r9
        pop r8
        pop rdx
        pop rcx
        pop rbp
        popfq
        ret
ENDM

vicious_track_cell PROC
        SAVED_CALL vicious_app_track_cell_of
vicious_track_cell ENDP

vicious_shadow_view PROC
        SAVED_CALL vicious_app_shadow_view_of
vicious_shadow_view ENDP

vicious_shadow_view_r12 PROC
        pushfq
        cmp eax, 80
        jae added
        mov rax, qword ptr [rax + rdx]
        mov r12, qword ptr [rax + rcx*8]
        popfq
        ret
added:
        push rdx
        push rax
        push rcx
        call vicious_shadow_view
        lea rsp, [rsp + 24]
        mov r12, rax
        popfq
        ret
vicious_shadow_view_r12 ENDP

vicious_shadow_view_r15 PROC
        pushfq
        cmp eax, 80
        jae added
        mov rax, qword ptr [rax + rdx]
        mov r15, qword ptr [rax + rcx*8]
        popfq
        ret
added:
        push rdx
        push rax
        push rcx
        call vicious_shadow_view
        lea rsp, [rsp + 24]
        mov r15, rax
        popfq
        ret
vicious_shadow_view_r15 ENDP

vicious_track_load_first PROC
        cmp edi, 5
        jae added
        mov r12, qword ptr [r13 + rdi*8]
        ret
added:
        push rax
        push r13
        push rdi
        push 0
        call vicious_track_cell
        lea rsp, [rsp + 24]
        mov r12, qword ptr [rax]
        pop rax
        ret
vicious_track_load_first ENDP

vicious_track_store_first PROC
        cmp edi, 5
        jae added
        mov qword ptr [r13 + rdi*8], r12
        ret
added:
        push rax
        push r13
        push rdi
        push 0
        call vicious_track_cell
        lea rsp, [rsp + 24]
        mov qword ptr [rax], r12
        pop rax
        ret
vicious_track_store_first ENDP

vicious_track_clear_second PROC
        pushfq
        cmp edi, 5
        jae added
        mov qword ptr [r13 + rdi*8 + 28h], 0
        popfq
        ret
added:
        push rax
        push r13
        push rdi
        push 1
        call vicious_track_cell
        lea rsp, [rsp + 24]
        mov qword ptr [rax], 0
        pop rax
        popfq
        ret
vicious_track_clear_second ENDP

vicious_track_load_second PROC
        cmp r12d, 5
        jae added
        mov rbx, qword ptr [r14 + r12*8 + 28h]
        ret
added:
        push rax
        push r14
        push r12
        push 1
        call vicious_track_cell
        lea rsp, [rsp + 24]
        mov rbx, qword ptr [rax]
        pop rax
        ret
vicious_track_load_second ENDP

vicious_track_store_second PROC
        cmp r12d, 5
        jae added
        mov qword ptr [r14 + r12*8 + 28h], rbx
        ret
added:
        push rax
        push r14
        push r12
        push 1
        call vicious_track_cell
        lea rsp, [rsp + 24]
        mov qword ptr [rax], rbx
        pop rax
        ret
vicious_track_store_second ENDP

vicious_track_clear_first PROC
        pushfq
        cmp r12d, 5
        jae added
        mov qword ptr [r14 + r12*8], 0
        popfq
        ret
added:
        push rax
        push r14
        push r12
        push 0
        call vicious_track_cell
        lea rsp, [rsp + 24]
        mov qword ptr [rax], 0
        pop rax
        popfq
        ret
vicious_track_clear_first ENDP

END
