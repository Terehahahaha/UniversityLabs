BITS 16
org 0x7C00

%define TTY          0x0E
%define KERNEL_ENTRY 0x11000

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    ; полоса с подчёркиваниями для 26 букв
    mov ah, 0x02
    xor bh, bh
    mov dh, 1
    xor dl, dl
    int 0x10
    mov cx, 26
.u_ln:
    mov al, '_'
    mov ah, TTY
    int 0x10
    mov al, ' '
    mov ah, TTY
    int 0x10
    loop .u_ln

    xor ax, ax
    mov [mask], ax
    mov [mask+2], ax

; ===== выбор букв =====
.key:
    xor ax, ax
    int 0x16                 
    cmp ah, 0x1C             
    je  .boot

    mov dl, al
    cmp dl, 'A'
    jb  .by_scan
    cmp dl, 'Z'
    jbe .upper
    cmp dl, 'a'
    jb  .by_scan
    cmp dl, 'z'
    ja  .by_scan
.lower:
    sub dl, 'a'
    jmp .toggle
.upper:
    add dl, 32
    jmp .lower

.by_scan:
    mov bl, ah
    mov dl, 0xFF
    ; Q..P
    cmp bl, 0x10
    jb  .row2
    cmp bl, 0x19
    ja  .row2
    mov al, bl
    sub al, 0x10
    xor ah, ah
    mov si, row1_tbl
    add si, ax
    mov dl, [si]
    jmp .toggle
.row2:
    ; A..L
    cmp bl, 0x1E
    jb  .row3
    cmp bl, 0x26
    ja  .row3
    mov al, bl
    sub al, 0x1E
    xor ah, ah
    mov si, row2_tbl
    add si, ax
    mov dl, [si]
    jmp .toggle
.row3:
    ; Z..M
    cmp bl, 0x2C
    jb  .key
    cmp bl, 0x32
    ja  .key
    mov al, bl
    sub al, 0x2C
    xor ah, ah
    mov si, row3_tbl
    add si, ax
    mov dl, [si]

.toggle:
    cmp dl, 0xFF
    je  .key

    mov cl, dl
    mov si, mask
    cmp cl, 16
    jb  .setb
    sub cl, 16
    add si, 2
.setb:
    mov bx, 1
    shl bx, cl
    xor word [si], bx

    ; курсор под букву (2*index)
    push si
    push bx
    push dx
    mov ah, 0x02
    xor bh, bh
    mov dh, 1
    mov al, dl
    shl al, 1
    mov dl, al
    int 0x10
    pop dx
    pop bx
    pop si

    mov al, '_'
    test word [si], bx
    jz   .pr
    mov al, 'a'
    add al, dl
.pr:
    mov ah, TTY
    int 0x10
    jmp .key

; ===== загрузка ядра PE =====
.boot:
    ; сохранить маску -> 0000:9000
    push ds
    xor ax, ax
    mov es, ax
    mov di, 0x9000
    mov ax, [mask]
    mov [es:di], ax
    mov ax, [mask+2]
    mov [es:di+2], ax
    pop ds

    mov dl, 0x01          ; drive B:

    ; .text: 14 секторов, от сектора 2
    mov bx, 0x1100
    mov es, bx
    xor bx, bx
    xor dh, dh
    xor ch, ch
    mov cl, 2
    mov ah, 0x02
    mov al, 14
    int 0x13
    jc  disk_error

    ; .data: 57 секторов, от сектора 16
	mov bx, 0x1300
	mov es, bx
	xor bx, bx
	xor dh, dh
	xor ch, ch
	mov cl, 16
	mov ah, 0x02
	mov al, 57
	int 0x13
	jc  disk_error


    ; очистим экран в реальном режиме
    mov ax, 0x0600
    mov bh, 0x07
    mov cx, 0
    mov dx, 0x184F
    int 0x10

    ; ===== protected mode =====
    cli
    lgdt [gdtptr]
    in   al, 0x92
    or   al, 2
    out  0x92, al
    mov eax, cr0
    or  eax, 1
    mov cr0, eax
    jmp 0x08:pm32

row1_tbl db 16,22,4,17,19,24,20,8,14,15
row2_tbl db 0,18,3,5,6,7,9,10,11
row3_tbl db 25,23,2,21,1,13,12
mask     dd 0

; GDT flat
gdt:
    dq 0
    dw 0xFFFF,0x0000,0x9A00,0x00CF   ; 0x08 code
    dw 0xFFFF,0x0000,0x9200,0x00CF   ; 0x10 data
gdt_end:
gdtptr:
    dw gdt_end - gdt - 1
    dd gdt

disk_error:
    mov si, msg
    mov ah, 0x0E
.err:
    lodsb
    test al, al
    jz   $
    mov bl, 0x04
    int 0x10
    jmp  .err
msg db 'Disk read error',0

[BITS 32]
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax
    mov eax, KERNEL_ENTRY
    call eax
.hang:
    hlt
    jmp .hang

[BITS 16]
times 510-($-$$) db 0
dw 0xAA55