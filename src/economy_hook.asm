option casemap:none
extern DirtEconomyTick:proc
extern DirtOriginalHud:qword
extern DirtHudWorldInRbx:byte
extern DirtHudNetOffset:qword
.code
DirtEconomyHud proc frame
    sub rsp, 88h
    .allocstack 88h
    .endprolog
    mov [rsp+20h], rcx
    mov [rsp+28h], rdx
    mov [rsp+30h], r8
    mov [rsp+38h], r9
    movdqu [rsp+40h], xmm1
    movdqu [rsp+50h], xmm2
    movdqu [rsp+60h], xmm3
    mov rcx, r14
    mov r10, [DirtHudNetOffset]
    mov r8, [rsp+r10]
    cmp byte ptr [DirtHudWorldInRbx], 0
    je call_tick
    mov rcx, rbx

call_tick:
    movapd xmm1, xmm0
    call DirtEconomyTick
    movdqu xmm1, [rsp+40h]
    movdqu xmm2, [rsp+50h]
    movdqu xmm3, [rsp+60h]
    mov rcx, [rsp+20h]
    mov rdx, [rsp+28h]
    mov r8, [rsp+30h]
    mov r9, [rsp+38h]
    add rsp, 88h
    jmp qword ptr [DirtOriginalHud]
DirtEconomyHud endp
end

