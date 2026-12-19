; The title's density functions, detoured (population.cpp says which and
; why). Each stub calls the title's own function through its relay and
; multiplies the f32 it returns in xmm0 by the share asked for. The flags
; and every other register are left as the title's function leaves them;
; the stack keeps the call's alignment and the home space.

EXTERN vicious_population_original:QWORD
EXTERN vicious_population_scale:DWORD

.code

DENSITY MACRO name, slot, share
name PROC FRAME
        pushfq
        .allocstack 8
        sub rsp, 20h
        .allocstack 20h
        .endprolog
        call qword ptr [vicious_population_original + slot * 8]
        vmulss xmm0, xmm0, dword ptr [vicious_population_scale + share * 4]
        add rsp, 20h
        popfq
        ret
name ENDP
ENDM

; The people's pool cap (share 0: the people's, never above 1).
DENSITY vicious_population_cap_stub, 0, 0
; The people walking about and at scenario spots (share 1).
DENSITY vicious_population_people_stub, 1, 1
DENSITY vicious_population_scenario_stub, 2, 1
; The vehicles on the roads and the parked ones (share 2).
DENSITY vicious_population_roads_stub, 3, 2
DENSITY vicious_population_parked_stub, 4, 2

END
