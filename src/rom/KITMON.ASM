; ======================================================================
; KITMON.ASM - the monitor program (ROM) of the virtual MDA-8086 kit
;
; The lab's kit has its monitor in two EPROMs (U7, U8), F0000H-FFFFFH. Their contents
; are not public, so this is a new monitor, written from the manual: the same keys,
; LCD texts, register pages and single steps in KIT mode (manual, chapters 2 and 3) and
; the same serial commands in PC mode (chapter 4). It runs on the virtual kit's 8086,
; from address F000:2000, exactly like the real one runs on the board.
;
; Assembled by tools/gen_rom.py into src/kitrom.c.
; ======================================================================

; ---------------------------------------------------------------- ports
LCDC    EQU  00H               ; LCD command
LCDS    EQU  02H               ; LCD status (bit 7 = busy)
LCDD    EQU  04H               ; LCD data
KEY     EQU  01H               ; keypad: bit 7 = 0 key pressed, bit 6 = SELECT MODE
SIOD    EQU  08H               ; 8251 data
SIOC    EQU  0AH               ; 8251 control / status
PIT0    EQU  09H               ; 8253 counter 0 = baud rate
PITC    EQU  0FH               ; 8253 control
SPK     EQU  11H               ; speaker and LED2

; ---------------------------------------------------------------- RAM of the monitor (segment 0)
LINE    EQU  0E00H             ; the command line, 80 bytes
WAITF   EQU  0E50H             ; 1 = waiting for a key or a character
PCMODE  EQU  0E51H             ; SELECT MODE at RESET: 1 = PC
STATE   EQU  0E52H             ; 0 title, 1 AD, 2 ":", 3 DA, 4 registers
PAGENO  EQU  0E53H             ; register page 0-3
OUTDEV  EQU  0E54H             ; characters go to: 0 = LCD, 1 = PC
INTNO   EQU  0E55H             ; number of the interrupt that came
DSEG    EQU  0E56H             ; the address shown by AD
DOFF    EQU  0E58H
NSEG    EQU  0E5AH             ; where the D command goes on
NOFF    EQU  0E5CH
STKTOP  EQU  0F80H             ; stack of the monitor
REGS    EQU  0F80H             ; the program's registers, in the order of the R command
R_AX    EQU  REGS+0
R_BX    EQU  REGS+2
R_CX    EQU  REGS+4
R_DX    EQU  REGS+6
R_SP    EQU  REGS+8
R_BP    EQU  REGS+10
R_SI    EQU  REGS+12
R_DI    EQU  REGS+14
R_DS    EQU  REGS+16
R_ES    EQU  REGS+18
R_SS    EQU  REGS+20
R_CS    EQU  REGS+22
R_IP    EQU  REGS+24
R_FL    EQU  REGS+26

USERSP  EQU  0540H             ; SP and IP after RESET
USERIP  EQU  1000H

CODE    SEGMENT
        ASSUME CS:CODE, DS:NOTHING, ES:NOTHING, SS:NOTHING
        ORG  2000H

; ======================================================================
; RESET: FFFF:0000 jumps here
; ======================================================================
START:  CLI
        CLD
        XOR  AX,AX
        MOV  DS,AX
        MOV  ES,AX
        MOV  SS,AX
        MOV  SP,STKTOP
        OUT  SPK,AL
        OUT  KEY,AL            ; forget an old key
        MOV  BYTE PTR DS:[WAITF],0

        ; registers of the program: all 0, SP = 0540H, IP = 1000H
        MOV  DI,REGS
        MOV  CX,14
        REP  STOSW
        MOV  WORD PTR DS:[R_SP],USERSP
        MOV  WORD PTR DS:[R_IP],USERIP
        MOV  DS:[DSEG],AX
        MOV  WORD PTR DS:[DOFF],USERIP
        MOV  DS:[NSEG],AX
        MOV  WORD PTR DS:[NOFF],USERIP
        MOV  DS:[STATE],AL
        MOV  DS:[PAGENO],AL

        ; every interrupt goes to the monitor until the program sets its own vector
        XOR  DI,DI
        MOV  AX,OFFSET STUBS
        MOV  CX,256
VEC1:   STOSW
        MOV  ES:[DI],CS
        INC  DI
        INC  DI
        ADD  AX,3
        LOOP VEC1
        MOV  WORD PTR DS:[1*4],OFFSET TRAP1    ; single step
        MOV  WORD PTR DS:[2*4],OFFSET NMI2     ; MON key
        MOV  WORD PTR DS:[3*4],OFFSET BRK3     ; INT 3

        MOV  CX,6000           ; the LCD needs 15 ms after power on
        LOOP $
        CALL LCDINI

        ; memory check: one byte of every 256, contents are kept
        MOV  BX,0
        MOV  CX,256
MEM1:   MOV  AL,[BX]
        MOV  AH,AL
        NOT  AL
        MOV  [BX],AL
        CMP  AL,[BX]
        MOV  [BX],AH
        JNE  MEMBAD
        INC  BH
        LOOP MEM1

        IN   AL,KEY            ; SELECT MODE: +5V (PC) or G (KIT)
        TEST AL,40H
        JZ   KITST
        JMP  PCST

MEMBAD: MOV  SI,OFFSET MMEM
        CALL LINE1
        JMP  $

; ======================================================================
; KIT mode: keypad and LCD
; ======================================================================
KITST:  MOV  BYTE PTR DS:[PCMODE],0
        MOV  BYTE PTR DS:[OUTDEV],0
        MOV  SI,OFFSET MKIT
        CALL LINE1
        MOV  SI,OFFSET MTEL
        CALL LINE2

KLOOP:  CALL GETKEY            ; AL = 00-0F digit, 10-17 function key
        CMP  AL,10H
        JB   DIGIT
        AND  AX,7
        SHL  AX,1
        MOV  BX,AX
        JMP  WORD PTR CS:KTAB[BX]

KTAB    DW   KCOLON, KSTP, KGO, KREG, KMINUS, KPLUS, KDA, KAD

; ---- 0 ... F: shift the digit into the field with the cursor
DIGIT:  MOV  AH,DS:[STATE]
        MOV  BX,DSEG
        CMP  AH,1
        JE   DIG1
        MOV  BX,DOFF
        CMP  AH,2
        JE   DIG1
        CMP  AH,3
        JNE  KLOOP             ; no field: nothing to do
        CALL CURADR            ; ES:DI = the address shown
        MOV  AH,ES:[DI]
        MOV  CL,4
        SHL  AH,CL
        OR   AL,AH
        MOV  ES:[DI],AL
        JMP  SHOW
DIG1:   MOV  DX,[BX]
        MOV  CL,4
        SHL  DX,CL
        OR   DL,AL
        MOV  [BX],DX
        JMP  SHOW

; ---- AD, ":", DA: choose the field
KAD:    MOV  AL,1
        JMP  SHORT FIELD
KCOLON: MOV  AL,2
        JMP  SHORT FIELD
KDA:    MOV  AL,3
FIELD:  MOV  DS:[STATE],AL

; the address and its byte:  "Seg.  0set  data" / "0000  1000  FF"
SHOW:   MOV  AL,0CH            ; no cursor while writing
        CALL LCDCMD
        MOV  SI,OFFSET MHEAD
        CALL LINE1
        MOV  AL,0C0H
        CALL LCDCMD
        MOV  AX,DS:[DSEG]
        CALL PWORD
        CALL SPACE2
        MOV  AX,DS:[DOFF]
        CALL PWORD
        CALL SPACE2
        CALL CURADR
        MOV  AL,ES:[DI]
        CALL PBYTE
        CALL SPACE2
        MOV  BL,DS:[STATE]     ; cursor under the field: column 3, 10 or 14
        MOV  BH,0
        MOV  AL,CS:CURS[BX]
        CALL LCDCMD
        MOV  AL,0EH
        CALL LCDCMD
        JMP  KLOOP
CURS    DB   0C0H, 0C3H, 0CAH, 0CEH

; ---- REG: the first register page
KREG:   MOV  BYTE PTR DS:[PAGENO],0
SHREG:  MOV  BYTE PTR DS:[STATE],4
        CALL REGPAG
        JMP  KLOOP

; ---- + and -: next / previous address, byte or page
KPLUS:  MOV  CX,1
        JMP  SHORT KSTEP
KMINUS: MOV  CX,-1
KSTEP:  MOV  AL,DS:[STATE]
        CMP  AL,1
        JB   KSEND
        JA   KST2
        ADD  DS:[DSEG],CX      ; AD: the segment
        JMP  SHOW
KST2:   CMP  AL,4
        JE   KST3
        ADD  DS:[DOFF],CX      ; ":" and DA: the offset
        JMP  SHOW
KST3:   ADD  DS:[PAGENO],CL    ; registers: the page
        AND  BYTE PTR DS:[PAGENO],3
        JMP  SHREG
KSEND:  JMP  KLOOP

; ---- GO: from the address shown (AD, ":"), else from CS:IP
KGO:    MOV  AL,DS:[STATE]
        DEC  AL
        CMP  AL,2
        JAE  KGO1
        MOV  AX,DS:[DSEG]
        MOV  DS:[R_CS],AX
        MOV  AX,DS:[DOFF]
        MOV  DS:[R_IP],AX
KGO1:   JMP  RUN

; ---- STP: one instruction at CS:IP
KSTP:   JMP  RUN1

; ---- one register page on the LCD
REGPAG: MOV  AL,0CH
        CALL LCDCMD
        MOV  AL,DS:[PAGENO]
        MOV  AH,0
        MOV  CL,2
        SHL  AX,CL
        MOV  BX,AX             ; BX = number of the first register on the page
        MOV  AL,80H
        CALL LCDCMD
        CALL PREG
        CALL SPACE2
        CALL PREG
        MOV  AL,0C0H
        CALL LCDCMD
        CMP  BX,14
        JAE  REGP1
        CALL PREG
        CALL SPACE2
        JMP  PREG
REGP1:  MOV  AL,'='            ; "=o..ts.ap." = the flags that are 1
        CALL PUTC
        MOV  DL,0
        CALL PFLAGS
        MOV  CX,6
REGP2:  CALL SPACE
        LOOP REGP2
        RET

; ---- ES:DI = the address shown by AD
CURADR: PUSH AX
        MOV  AX,DS:[DSEG]
        MOV  ES,AX
        MOV  DI,DS:[DOFF]
        POP  AX
        RET

; ======================================================================
; start a program: registers from the REGS area
; ======================================================================
RUN:    AND  WORD PTR DS:[R_FL],0ED5H  ; T = 0
        MOV  DX,DS:[R_FL]
        JMP  SHORT RUN2
RUN1:   MOV  DX,DS:[R_FL]
        AND  DX,0FD5H
        OR   DX,0100H          ; T = 1: interrupt 1 comes after one instruction
RUN2:   MOV  AX,DS:[R_SS]
        MOV  SS,AX
        MOV  SP,DS:[R_SP]
        PUSH DX
        PUSH WORD PTR DS:[R_CS]
        PUSH WORD PTR DS:[R_IP]
        MOV  BX,DS:[R_BX]
        MOV  CX,DS:[R_CX]
        MOV  DX,DS:[R_DX]
        MOV  BP,DS:[R_BP]
        MOV  SI,DS:[R_SI]
        MOV  DI,DS:[R_DI]
        MOV  ES,DS:[R_ES]
        MOV  AX,DS:[R_AX]
        MOV  DS,DS:[R_DS]
        IRET

; ======================================================================
; back from a program: single step, MON key, INT 3, any other interrupt
; ======================================================================
NMI2:   PUSH BP
        MOV  BP,SP
        CMP  WORD PTR [BP+4],0F000H    ; the monitor itself was running:
        POP  BP
        JNE  NMI2A
        IRET                           ; MON changes nothing
NMI2A:  PUSH DS
        PUSH AX
        MOV  AL,2
        JMP  SHORT SAVE
TRAP1:  PUSH DS
        PUSH AX
        MOV  AL,1
        JMP  SHORT SAVE
BRK3:   PUSH DS
        PUSH AX
        MOV  AL,3
        JMP  SHORT SAVE

; the other vectors point to 256 CALLs; the return address tells which one it was
; stack: return address, IP, CS, flags
ANYINT: PUSH DS
        PUSH AX
        MOV  AX,0
        MOV  DS,AX
        POP  WORD PTR DS:[R_AX]
        POP  WORD PTR DS:[R_DS]
        POP  AX
        MOV  DS:[R_BX],BX
        SUB  AX,OFFSET STUBS+3
        MOV  BL,3
        DIV  BL                ; AL = number of the interrupt
        MOV  DS:[INTNO],AL
        MOV  BX,DS:[R_BX]
        JMP  SHORT SAVE3

; stack: AX, DS, IP, CS, flags; AL = number
SAVE:   PUSH BX
        MOV  BX,0
        MOV  DS,BX
        MOV  DS:[INTNO],AL
        POP  BX
        POP  WORD PTR DS:[R_AX]
        POP  WORD PTR DS:[R_DS]

SAVE3:  POP  WORD PTR DS:[R_IP]
        POP  WORD PTR DS:[R_CS]
        POP  AX
        AND  AX,0FD5H
        MOV  DS:[R_FL],AX
        MOV  DS:[R_SP],SP
        MOV  DS:[R_SS],SS
        MOV  DS:[R_ES],ES
        MOV  DS:[R_BX],BX
        MOV  DS:[R_CX],CX
        MOV  DS:[R_DX],DX
        MOV  DS:[R_BP],BP
        MOV  DS:[R_SI],SI
        MOV  DS:[R_DI],DI
        XOR  AX,AX
        MOV  SS,AX
        MOV  SP,STKTOP
        MOV  ES,AX
        CLD
        CMP  BYTE PTR DS:[PCMODE],0
        JE   BACK1
        JMP  PCBACK

BACK1:  MOV  BYTE PTR DS:[OUTDEV],0
        CALL LCDINI            ; the program may have changed the LCD
        MOV  BYTE PTR DS:[PAGENO],3
        MOV  AL,DS:[INTNO]
        DEC  AL
        CMP  AL,3
        JAE  BACK2
        JMP  SHREG             ; steps, MON and INT 3: IP and flags
BACK2:  CALL PCAUSE            ; "Divide Error !!" ...
        MOV  AL,0C0H
        CALL LCDCMD
        MOV  SI,OFFSET MCSIP
        CALL PSTR
        MOV  AX,DS:[R_CS]
        CALL PWORD
        MOV  AL,':'
        CALL PUTC
        MOV  AX,DS:[R_IP]
        CALL PWORD
        MOV  BYTE PTR DS:[STATE],4
        JMP  KLOOP

; ---- name of an unexpected interrupt
PCAUSE: MOV  AL,DS:[INTNO]
        MOV  SI,OFFSET MDIV
        OR   AL,AL
        JZ   PCAU1
        MOV  SI,OFFSET MOVF
        CMP  AL,4
        JE   PCAU1
        MOV  SI,OFFSET MINT
        CALL PSTR
        MOV  AL,DS:[INTNO]
        CALL PBYTE
        MOV  SI,OFFSET MINT2
PCAU1:  JMP  PSTR

; ======================================================================
; PC mode: serial monitor, 9600 baud
; ======================================================================
PCST:   MOV  BYTE PTR DS:[PCMODE],1
        MOV  BYTE PTR DS:[OUTDEV],0
        MOV  SI,OFFSET MPC
        CALL LINE1
        MOV  SI,OFFSET MTEL
        CALL LINE2
        CALL SIOINI
        MOV  BYTE PTR DS:[OUTDEV],1
        MOV  SI,OFFSET MBAN
        CALL PSTR

PROMPT: MOV  SP,STKTOP
        XOR  AX,AX
        MOV  DS,AX
        MOV  ES,AX
        CLD
        MOV  SI,OFFSET MPRO    ; "8086 >"
        CALL PSTR
        CALL GETLIN
        CALL CRLF
        MOV  SI,LINE
        CALL SKIPSP
        LODSB
        OR   AL,AL
        JZ   PROMPT
        MOV  BX,OFFSET CMDS
CMD1:   CMP  BYTE PTR CS:[BX],0
        JE   CMDERR
        CMP  AL,CS:[BX]
        JE   CMD2
        ADD  BX,3
        JMP  CMD1
CMD2:   JMP  WORD PTR CS:[BX+1]

CMDS    DB   '?'
        DW   HELP
        DB   'E'
        DW   ENTER1
        DB   'D'
        DW   DUMP
        DB   'R'
        DW   REGCMD
        DB   'M'
        DW   MOVE1
        DB   'F'
        DW   FILL
        DB   'L'
        DW   LOAD
        DB   'G'
        DW   GOCMD
        DB   'T'
        DW   TRACE
        DB   0

CMDERR: MOV  SI,OFFSET MERR
        CALL PSTR
        JMP  PROMPT

HELP:   MOV  SI,OFFSET MHELP
        CALL PSTR
        JMP  PROMPT

; ---- E segment:offset     the "/" goes back, an empty line ends
ENTER1: CALL GETADR
        JC   CMDERR
        MOV  ES,DX
        MOV  DI,AX
ENT1:   CALL PADDR
        CALL SPACE
        MOV  AL,ES:[DI]
        CALL PBYTE
        MOV  SI,OFFSET MASK1   ; " ? "
        CALL PSTR
        CALL GETLIN
        CALL CRLF
        MOV  SI,LINE
        CALL SKIPSP
        MOV  AL,[SI]
        OR   AL,AL
        JZ   ENT9
        CMP  AL,'/'
        JNE  ENT2
        DEC  DI
        JMP  ENT1
ENT2:   CALL GETHEX
        JC   ENT3
        MOV  ES:[DI],AL
        INC  DI
        JMP  ENT1
ENT3:   MOV  AL,7
        CALL PUTC
        JMP  ENT1
ENT9:   JMP  PROMPT

; ---- D segment:offset length     without length 80H bytes, without address the next ones
DUMP:   CALL SKIPSP
        CMP  BYTE PTR [SI],0
        JE   DMP1
        CALL GETADR
        JC   CMDER1
        MOV  DS:[NSEG],DX
        MOV  DS:[NOFF],AX
DMP1:   CALL SKIPSP
        MOV  CX,80H
        CMP  BYTE PTR [SI],0
        JE   DMP2
        CALL GETHEX
        JC   CMDER1
        MOV  CX,AX
DMP2:   ADD  CX,15             ; whole lines
        SHR  CX,1
        SHR  CX,1
        SHR  CX,1
        SHR  CX,1
        JNZ  DMP3
        INC  CX
DMP3:   MOV  ES,DS:[NSEG]
        MOV  DI,DS:[NOFF]
DMP4:   PUSH CX
        PUSH DI
        CALL PADDR
        CALL SPACE
        MOV  CX,16
DMP5:   MOV  AL,ES:[DI]
        INC  DI
        CALL PBYTE
        CALL SPACE
        CMP  CX,9
        JNE  DMP6
        MOV  AL,'-'
        CALL PUTC
        CALL SPACE
DMP6:   LOOP DMP5
        CALL SPACE
        POP  DI
        MOV  CX,16
DMP7:   MOV  AL,ES:[DI]
        INC  DI
        CMP  AL,' '
        JB   DMP8
        CMP  AL,7EH
        JBE  DMP9
DMP8:   MOV  AL,'.'
DMP9:   CALL PUTC
        LOOP DMP7
        CALL CRLF
        POP  CX
        LOOP DMP4
        MOV  DS:[NOFF],DI
        JMP  PROMPT
CMDER1: JMP  CMDERR

; ---- R          all registers
; ---- R name     change them one after another, an empty line ends
REGCMD: CALL SKIPSP
        MOV  AX,[SI]
        OR   AL,AL
        JNZ  REGC1
        CALL PREGS
        JMP  PROMPT
REGC1:  MOV  BX,0
REGC2:  CMP  AX,WORD PTR CS:RNAMES[BX]
        JE   REGC3
        INC  BX
        INC  BX
        CMP  BX,28
        JB   REGC2
        JMP  CMDERR
REGC3:  SHR  BX,1
REGC4:  CALL PREG              ; "AX=0000", BX goes to the next one
        CALL SPACE
        CALL GETLIN
        CALL CRLF
        MOV  SI,LINE
        CALL SKIPSP
        CMP  BYTE PTR [SI],0
        JE   REGC9
        CALL GETHEX
        JC   CMDER1
        MOV  DI,BX
        SHL  DI,1
        MOV  WORD PTR DS:[REGS-2+DI],AX
        CMP  BX,14
        JB   REGC4
REGC9:  JMP  PROMPT

; ---- M address1 length address2
MOVE1:  CALL GETADR
        JC   CMDER1
        PUSH DX
        PUSH AX
        CALL GETNUM
        JC   CMDER1
        INC  AX                ; the manual moves FFH and gets 100H bytes: whole words
        AND  AL,0FEH
        PUSH AX
        CALL GETAD2            ; without segment: the same as address1
        JC   CMDER1
        MOV  DI,AX
        MOV  ES,DX
        POP  CX
        POP  SI
        POP  DS
        JCXZ MOV9
        CMP  SI,DI             ; overlapping upwards: start at the end
        JAE  MOV2
        STD
        ADD  SI,CX
        ADD  DI,CX
        DEC  SI
        DEC  DI
MOV2:   REP  MOVSB
MOV9:   JMP  PROMPT

; ---- F address length data      1234 fills 12 34 12 34 ...
FILL:   CALL GETADR
        JC   CMDER1
        MOV  ES,DX
        MOV  DI,AX
        CALL GETNUM
        JC   CMDER1
        INC  AX
        SHR  AX,1
        MOV  DX,AX             ; number of words
        CALL SKIPSP
        CALL GETHEX
        JNC  FIL1
        JMP  CMDERR
FIL1:   XCHG AL,AH
        CMP  CL,3              ; one byte: twice the same
        JAE  FIL2
        MOV  AL,AH
FIL2:   MOV  CX,DX
        REP  STOSW
        JMP  PROMPT

; ---- G segment:offset
GOCMD:  CALL SKIPSP
        CMP  BYTE PTR [SI],0
        JE   GO1
        CALL GETADR
        JNC  GO0
        JMP  CMDERR
GO0:    MOV  DS:[R_CS],DX
        MOV  DS:[R_IP],AX
GO1:    MOV  SI,OFFSET MGO
        CALL PSTR
        MOV  ES,DS:[R_CS]
        MOV  DI,DS:[R_IP]
        CALL PADDR
        CALL SPACE
        CALL CRLF
        CALL SIOEMP
        JMP  RUN

; ---- T: one instruction
TRACE:  CALL SIOEMP
        JMP  RUN1

; ---- a program came back
PCBACK: CALL SIOINI            ; it may have used the 8251 itself
        MOV  BYTE PTR DS:[OUTDEV],1
        MOV  AL,DS:[INTNO]
        CMP  AL,1
        JE   PCB2
        PUSH AX
        CALL CRLF
        POP  AX
        CMP  AL,4
        JAE  PCB1
        CMP  AL,1
        JAE  PCB2
PCB1:   CALL SPACE2
        CALL SPACE
        CALL PCAUSE
        CALL CRLF
PCB2:   CALL PREGS
        JMP  PROMPT

; ---- L: Intel HEX records, every character is sent back
LOAD:   MOV  SI,OFFSET MLOAD
        CALL PSTR
        XOR  AX,AX
        MOV  ES,AX
LOA1:   CALL SIOIN             ; look for ":"
        CMP  AL,1BH            ; ESC gives up
        JE   LOA8
        CALL PUTC
        CMP  AL,':'
        JNE  LOA1
        MOV  DH,0              ; check sum
        CALL INBYTE            ; number of bytes
        JC   LOA6
        MOV  CL,AL
        MOV  CH,0
        OR   AL,AL
        JZ   LOA5              ; 00 = the last record
        CALL INBYTE            ; address
        JC   LOA6
        MOV  AH,AL
        CALL INBYTE
        JC   LOA6
        MOV  DI,AX
        CALL INBYTE            ; type
        JC   LOA6
        MOV  AH,AL
LOA2:   CALL INBYTE
        JC   LOA6
        OR   AH,AH             ; only type 00 holds a program
        JNZ  LOA3
        STOSB
LOA3:   LOOP LOA2
        CALL INBYTE            ; check sum: everything together is 0
        JC   LOA6
        OR   DH,DH
        JZ   LOA1
        MOV  SI,OFFSET MSUM
        JMP  SHORT LOA7
LOA5:   MOV  SI,OFFSET MOK
        JMP  SHORT LOA7
LOA6:   MOV  SI,OFFSET MDATA
LOA7:   CALL SWALLO            ; the rest of the last record
        CALL PSTR
        JMP  PROMPT
LOA8:   CALL CRLF
        JMP  PROMPT

; two hex digits from the PC -> AL, added to DH; CY = not a hex digit
INBYTE: PUSH BX
        CALL INDIG
        JC   INB9
        MOV  BL,AL
        SHL  BL,1
        SHL  BL,1
        SHL  BL,1
        SHL  BL,1
        CALL INDIG
        JC   INB9
        OR   AL,BL
        ADD  DH,AL
        CLC
INB9:   POP  BX
        RET
INDIG:  CALL SIOIN
        CALL PUTC
        JMP  HEXVAL

; read and forget what is still coming (until 20 ms of silence)
SWALLO: MOV  CX,3000
SWA1:   IN   AL,SIOC
        TEST AL,2
        JNZ  SWA2
        LOOP SWA1
        RET
SWA2:   IN   AL,SIOD
        JMP  SWALLO

; ======================================================================
; the command line
; ======================================================================
; one line with echo -> LINE, in capitals, 0 at the end
GETLIN: PUSH ES
        PUSH DI
        MOV  AX,0
        MOV  ES,AX
        MOV  DI,LINE
GLI1:   CALL SIOIN
        CMP  AL,0DH
        JE   GLI9
        CMP  AL,8
        JE   GLI5
        CMP  AL,7FH
        JE   GLI5
        CMP  AL,' '
        JB   GLI1
        CMP  DI,LINE+78
        JAE  GLI1
        CALL PUTC
        CMP  AL,'a'
        JB   GLI2
        CMP  AL,'z'
        JA   GLI2
        SUB  AL,20H
GLI2:   STOSB
        JMP  GLI1
GLI5:   CMP  DI,LINE           ; back space
        JE   GLI1
        DEC  DI
        MOV  SI,OFFSET MBS
        CALL PSTR
        JMP  GLI1
GLI9:   MOV  AX,0
        STOSW
        POP  DI
        POP  ES
        RET

; SI to the next character that is not a space or a comma
SKIPSP: CMP  BYTE PTR [SI],' '
        JE   SKI1
        CMP  BYTE PTR [SI],','
        JE   SKI1
        RET
SKI1:   INC  SI
        JMP  SKIPSP

; character AL -> value AL; CY = not a hex digit
HEXVAL: SUB  AL,'0'
        JC   HEX9
        CMP  AL,10
        CMC
        JNC  HEX9
        AND  AL,0DFH           ; a-f like A-F
        SUB  AL,'A'-'0'
        JC   HEX9
        CMP  AL,6
        CMC
        JC   HEX9
        ADD  AL,10
        CLC
HEX9:   RET

; number at SI -> AX, CL = how many digits; CY = there is none
GETHEX: PUSH DX
        XOR  DX,DX
        MOV  CL,0
GHX1:   MOV  AL,[SI]
        CALL HEXVAL
        JC   GHX2
        SHL  DX,1
        SHL  DX,1
        SHL  DX,1
        SHL  DX,1
        OR   DL,AL
        INC  SI
        INC  CL
        JMP  GHX1
GHX2:   MOV  AX,DX
        POP  DX
        CMP  CL,1              ; no digit: CY = 1
        RET

GETNUM: CALL SKIPSP
        JMP  GETHEX

; address "segment:offset" or "offset" -> DX:AX
GETADR: XOR  DX,DX
GETAD2: CALL SKIPSP
        CALL GETHEX
        JC   GAD9
        CMP  BYTE PTR [SI],':'
        CLC
        JNE  GAD9
        INC  SI
        MOV  DX,AX
        CALL GETNUM
GAD9:   RET

; ======================================================================
; output: to the LCD or to the PC (OUTDEV). All registers are kept.
; ======================================================================
PUTC:   PUSH DS                ; (DS may be anything here)
        PUSH AX
        MOV  AX,0
        MOV  DS,AX
        POP  AX
        CMP  BYTE PTR DS:[OUTDEV],0
        POP  DS
        JNE  SIOOUT
        CALL LCDBUS
        OUT  LCDD,AL
        RET

SIOOUT: PUSH AX
SIO1:   IN   AL,SIOC
        TEST AL,1
        JZ   SIO1
        POP  AX
        OUT  SIOD,AL
        RET

SPACE2: CALL SPACE
SPACE:  PUSH AX
        MOV  AL,' '
        CALL PUTC
        POP  AX
        RET

CRLF:   PUSH AX
        MOV  AL,0DH
        CALL PUTC
        MOV  AL,0AH
        CALL PUTC
        POP  AX
        RET

; text at CS:SI, 0 at the end
PSTR:   PUSH AX
PST1:   MOV  AL,CS:[SI]
        INC  SI
        OR   AL,AL
        JZ   PST2
        CALL PUTC
        JMP  PST1
PST2:   POP  AX
        RET

PADDR:  MOV  AX,ES             ; ES:DI as 0000:1000
        CALL PWORD
        MOV  AL,':'
        CALL PUTC
        MOV  AX,DI
PWORD:  XCHG AL,AH
        CALL PBYTE
        XCHG AL,AH
PBYTE:  PUSH AX
        SHR  AL,1
        SHR  AL,1
        SHR  AL,1
        SHR  AL,1
        CALL PNIB
        POP  AX
PNIB:   PUSH AX
        AND  AL,0FH
        ADD  AL,90H            ; 0-15 -> '0'-'9', 'A'-'F'
        DAA
        ADC  AL,40H
        DAA
        CALL PUTC
        POP  AX
        RET

; register number BX as "AX=0000"; BX goes to the next one
PREG:   PUSH AX
        SHL  BX,1
        MOV  AL,CS:RNAMES[BX]
        CALL PUTC
        MOV  AL,CS:RNAMES+1[BX]
        CALL PUTC
        MOV  AL,'='
        CALL PUTC
        MOV  AX,DS:[REGS+BX]
        CALL PWORD
        SHR  BX,1
        INC  BX
        POP  AX
        RET

RNAMES  DB   'AXBXCXDXSPBPSIDIDSESSSCSIPFL'

; the 9 flags as "o..ts.ap."; DL = 1: with spaces between
PFLAGS: PUSH AX
        PUSH BX
        PUSH CX
        MOV  BX,DS:[R_FL]
        MOV  CL,4
        SHL  BX,CL             ; bit 15 = overflow
        MOV  SI,OFFSET FNAMES
PFL1:   MOV  AL,CS:[SI]
        INC  SI
        OR   AL,AL
        JZ   PFL9
        SHL  BX,1
        PUSHF
        CMP  AL,' '            ; a bit without a flag
        JNE  PFL2
        POPF
        JMP  PFL1
PFL2:   POPF
        JC   PFL3
        MOV  AL,'.'
PFL3:   CALL PUTC
        OR   DL,DL
        JZ   PFL1
        CALL SPACE
        JMP  PFL1
PFL9:   POP  CX
        POP  BX
        POP  AX
        RET
FNAMES  DB   'oditsz a p c',0

; all registers for the PC, 4 in a line
PREGS:  MOV  BX,0
PRE1:   CALL SPACE2
        CALL SPACE
        CALL PREG
        TEST BX,3
        JNZ  PRE2
        CALL CRLF
PRE2:   CMP  BX,14
        JB   PRE1
        CALL SPACE2
        CALL SPACE
        MOV  AL,'='
        CALL PUTC
        CALL SPACE
        MOV  DL,1
        CALL PFLAGS
        JMP  CRLF

; ======================================================================
; keypad
; ======================================================================
; wait for a key -> AL = its code; beep, LED2 blinks
GETKEY: MOV  BYTE PTR DS:[WAITF],1
GKE1:   IN   AL,KEY
        TEST AL,80H
        JNZ  GKE1
        AND  AL,1FH
        OUT  KEY,AL            ; ready for the next key
        MOV  BYTE PTR DS:[WAITF],0
        PUSH AX                ; the TONE routine of the manual
        MOV  AH,50
        MOV  AL,1
TON2:   MOV  CX,200
        OUT  SPK,AL
TON1:   LOOP TON1
        XOR  AL,1
        DEC  AH
        JNZ  TON2
        XOR  AL,AL
        OUT  SPK,AL
        POP  AX
        RET

; ======================================================================
; LCD
; ======================================================================
LCDINI: MOV  AL,38H            ; 8 bits, 2 lines, 5x7 dots
        CALL LCDCMD
        MOV  AL,0CH            ; display on, no cursor
        CALL LCDCMD
        MOV  AL,06H            ; the cursor moves to the right
        CALL LCDCMD
        MOV  AL,01H            ; clear
LCDCMD: CALL LCDBUS
        OUT  LCDC,AL
        RET
LCDBUS: PUSH AX                ; wait while it is busy
LCB1:   IN   AL,LCDS
        TEST AL,80H
        JNZ  LCB1
        POP  AX
        RET
LINE1:  MOV  AL,80H
        JMP  SHORT LCL1
LINE2:  MOV  AL,0C0H
LCL1:   CALL LCDCMD
        JMP  PSTR

; ======================================================================
; 8251 and 8253: 9600 baud, 8 bits, no parity, 1 stop bit
; ======================================================================
SIOINI: MOV  AL,36H            ; counter 0, square wave
        OUT  PITC,AL
        MOV  AL,16             ; 2.4576 MHz / 16 / 16 = 9600
        OUT  PIT0,AL
        MOV  AL,0
        OUT  PIT0,AL
        OUT  SIOC,AL           ; three times 0 and 40H: reset, whatever it was doing
        CALL SIOWAI
        OUT  SIOC,AL
        CALL SIOWAI
        OUT  SIOC,AL
        CALL SIOWAI
        MOV  AL,40H
        OUT  SIOC,AL
        CALL SIOWAI
        MOV  AL,4EH
        OUT  SIOC,AL
        CALL SIOWAI
        MOV  AL,27H
        OUT  SIOC,AL
SIOWAI: MOV  CX,10
        LOOP $
        RET

; one character from the PC -> AL (AH is kept)
SIOIN:  PUSH DS
        PUSH BX
        MOV  BX,0
        MOV  DS,BX
        MOV  BYTE PTR DS:[WAITF],1
SII1:   IN   AL,SIOC
        TEST AL,2
        JZ   SII1
        IN   AL,SIOD
        AND  AL,7FH
        MOV  BYTE PTR DS:[WAITF],0
        POP  BX
        POP  DS
        RET

; wait until the last character is on its way
SIOEMP: IN   AL,SIOC
        TEST AL,4
        JZ   SIOEMP
        RET

; ======================================================================
; texts
; ======================================================================
MKIT    DB   'MDE8086 Kit V9.5',0
MTEL    DB   'Midas2109-5964/5',0
MPC     DB   'Serial monitor !',0
MHEAD   DB   'Seg.  0set  data',0
MMEM    DB   'RAM Error !!',0
MCSIP   DB   'CS:IP=',0
MDIV    DB   'Divide Error !!',0
MOVF    DB   'Overflow !!',0
MINT    DB   'Interrupt ',0
MINT2   DB   ' !!',0
MBAN    DB   13,10,'** 8086 Monitor 9.5 **',13,10,'** Midas 2109-9964/5 **',13,10,13,10,0
MPRO    DB   '8086 >',0
MERR    DB   '   Command Error !!',7,13,10,0
MASK1   DB   ' ? ',0
MGO     DB   13,10,'Execute Address = ',0
MLOAD   DB   13,10,'   Down load start !!',13,10,0
MOK     DB   13,10,'   OK Completed !!',13,10,13,10,0
MSUM    DB   13,10,'   Check Sum Error !!',7,13,10,0
MDATA   DB   13,10,'   Data Error !!',7,13,10,0
MBS     DB   8,' ',8,0
MHELP   DB   'HELP..............................:COMMAND',13,10
        DB   'E segment : offset................: Enter Data To Memory',13,10
        DB   'D segment : offset length.........: Dump Memory Contents',13,10
        DB   'R [register name].................: Register Display & Change',13,10
        DB   'M address1, length, address2......: Move Memory From 1 to 2',13,10
        DB   'F address, length, data...........: Fill Memory With Any Data',13,10
        DB   'L Return key......................: Program Down Load',13,10
        DB   'G segment : offset................: Execute Program',13,10
        DB   'T.................................: Program 1 step execute',13,10,0

; ---- one CALL (3 bytes) for each of the 256 interrupts
STUBS   LABEL NEAR
        REPT 256
        CALL NEAR PTR ANYINT
        ENDM

CODE    ENDS
        END
