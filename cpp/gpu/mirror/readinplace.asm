; Reads of title memory in place (safecopy.cpp says when): one rep movsb.
;
; vicious_read_in_place(dst, src, len): copies len bytes from src to dst;
; eax 0 if done, 1 if a page faulted (part of dst may be written). The
; vectored handler in safecopy.cpp sends a thread that faults at the copy
; instruction (vicious_read_in_place_at) to vicious_read_in_place_fault.

PUBLIC vicious_read_in_place_at
PUBLIC vicious_read_in_place_fault
PUBLIC vicious_read_small_at
PUBLIC vicious_read_small_end
PUBLIC vicious_read_small_fault

.CODE

vicious_read_in_place PROC FRAME
        push rdi
        .pushreg rdi
        push rsi
        .pushreg rsi
        .endprolog
        mov rdi, rcx
        mov rsi, rdx
        mov rcx, r8
vicious_read_in_place_at::
        rep movsb
        xor eax, eax
        pop rsi
        pop rdi
        ret
vicious_read_in_place_fault::
        mov eax, 1
        pop rsi
        pop rdi
        ret
vicious_read_in_place ENDP

; vicious_read_small(dst, src, len), len 32 or more (VICIOUS_SMALL_COPY): as
; vicious_read_in_place, 32 bytes at a time with AVX2, the last 32
; overlapping. No push and no stack use, so a fault at any of its loads and
; stores ([vicious_read_small_at, vicious_read_small_end)) goes on at
; vicious_read_small_fault.
vicious_read_small PROC
        lea r9, [r8 - 32]
        xor eax, eax
vicious_read_small_at::
        vmovdqu ymm0, YMMWORD PTR [rdx + rax]
        vmovdqu YMMWORD PTR [rcx + rax], ymm0
        add rax, 32
        cmp rax, r9
        jb vicious_read_small_at
        vmovdqu ymm0, YMMWORD PTR [rdx + r9]
        vmovdqu YMMWORD PTR [rcx + r9], ymm0
vicious_read_small_end::
        vzeroupper
        xor eax, eax
        ret
vicious_read_small_fault::
        vzeroupper
        mov eax, 1
        ret
vicious_read_small ENDP

END
