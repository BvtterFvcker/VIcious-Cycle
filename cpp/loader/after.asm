; The thunk of an after-call site (cpp\loader\after.cpp). Entered from a
; site's stub with r11 = the site, the title's return address at [rsp] and
; the argument registers as the title set them.
EXTERN vicious_loader_after_enter:PROC
EXTERN vicious_loader_after_leave:PROC

.code
vicious_loader_after_thunk PROC
    push rcx
    push rdx
    push r8
    push r9
    sub rsp, 68h
    movups xmmword ptr [rsp + 20h], xmm0
    movups xmmword ptr [rsp + 30h], xmm1
    movups xmmword ptr [rsp + 40h], xmm2
    movups xmmword ptr [rsp + 50h], xmm3
    mov qword ptr [rsp + 60h], r10
    ; enter(site, where the return address is, rcx): the function the title called.
    mov r8, rcx
    lea rdx, [rsp + 88h]
    mov rcx, r11
    call vicious_loader_after_enter
    movups xmm0, xmmword ptr [rsp + 20h]
    movups xmm1, xmmword ptr [rsp + 30h]
    movups xmm2, xmmword ptr [rsp + 40h]
    movups xmm3, xmmword ptr [rsp + 50h]
    mov r10, qword ptr [rsp + 60h]
    add rsp, 68h
    pop r9
    pop r8
    pop rdx
    pop rcx
    ; The function returns to the second half below.
    lea r11, returned
    mov qword ptr [rsp], r11
    jmp rax
returned:
    lea rcx, [rsp - 8]
    sub rsp, 40h
    mov qword ptr [rsp + 20h], rax
    movups xmmword ptr [rsp + 28h], xmm0
    ; leave(where it was): runs the routine, gives the title's return address.
    call vicious_loader_after_leave
    mov r11, rax
    mov rax, qword ptr [rsp + 20h]
    movups xmm0, xmmword ptr [rsp + 28h]
    add rsp, 40h
    jmp r11
vicious_loader_after_thunk ENDP

END
