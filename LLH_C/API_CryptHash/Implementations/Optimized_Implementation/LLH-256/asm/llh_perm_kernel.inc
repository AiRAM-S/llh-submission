;=============================================================================
; LLH AVX-512 permutation kernel  --  SHARED, INSTANCE INDEPENDENT
;
; This file holds the entire hot path of an LLH hash: the 16/24-round
; permutation, the block loop and the fused one-shot hash. It contains **no**
; algorithm constants and **no** concrete register names, so the very same text
; serves every LLH instance whose state fits one 512-bit vector (LLH-256 with
; 32-bit words in ymm, LLH-512 with 64-bit words in zmm, ...).
;
; It is never assembled on its own. An instance file provides the contract
; below and then %includes this file:
;
;     nasm -i asm -f win64 -o build/llh_256_avx512.obj asm/llh_256_avx512.asm
;
; ---------------------------------------------------------------------------
; CONTRACT supplied by the instance file
; ---------------------------------------------------------------------------
; Machine profile (plain %defines)
;   LLH_BITS        word size in bits                      (documentation only)
;   RATE_BYTES      rate size in bytes
;   RATE_SHIFT      log2(RATE_BYTES)
;   RATE_MASK       RATE_BYTES - 1
;   TBL_STRIDE      bytes per permute-index table row      (8 * LLH_BITS / 8)
;   RC_STRIDE       bytes per round-constant table row     (same as TBL_STRIDE)
;   ROUNDS          number of rounds of the instance
;   VEC             the vector register class prefix, e.g. `ymm` or `zmm`
;
; Mask-register moves (the mask width follows the rate size)
;   TAIL_KMOV       kmovd / kmovq     byte-granular tail mask
;   TAIL_KMOV_GPR   eax   / rax       GPR holding that mask
;   RATE_KMOV       kmovd / kmovq     rate-lane mask
;   RATE_KMOV_GPR   eax   / rax
;
; Instruction aliases (dword forms for 32-bit words, qword forms for 64-bit)
;   VMOVA VMOVU VMOVU8 VMOVU_RAW VMOVW_GPR VPERM VTERN VROTLV VXOR VAND
;   VSHUF2 VINS2 VSHIFT_LDQ VUNPCKLD VUNPCKHD VUNPCKLQ VUNPCKHQ VSHUFD
;
; Registers
;   C0 C1 C2 C3     the four state columns   (AVX-512 registers, volatile)
;   P0 P1 P2 P3     pre-permutation snapshot (capacity feedback)
;   ROT1 ROT2 ROT3  family-rotation indices  (must be registers)
;   BLD0 BLD1 BLD2 BLD3 linear-mix indices    (must be registers)
;   COMPL           complement mask
;   SCR0 .. SCR5    scratch
;
; Exported symbol names (identical C prototype for every instance)
;   SYM_PERM        void SYM_PERM(void *columns);
;   SYM_ABSORB      void SYM_ABSORB(void *columns, const uint8_t *data, size_t len);
;   SYM_HASH        void SYM_HASH(const uint8_t *data, size_t len,
;                                 uint64_t len_bits, uint8_t *out);
;
; Macros for the two genuinely width-dependent steps
;   INIT_LEN dst, gpr64, gpr32   place a 64-bit length into lane 5 / 6 of the
;                                column `dst` (low and high half respectively)
;   SQUEEZE      out             interleave the first two lanes of the four
;                                columns into one rate block and store it
;
; Labels defined by the instance file in .rodata
;   shiftrows, build_perm, family_rot, complement_mask, capacity_mask,
;   ff_bytes, rc_table
;
; Everything else -- block ordering, capacity feedback, 0xFF padding, the
; double-ABI entry glue, vzeroupper discipline -- lives here and does not
; change between instances.
;=============================================================================

; XCALL: the argument registers differ between the two x86-64 ABIs, and the
; output format selects which set applies.
%ifidn __OUTPUT_FORMAT__, win64
%define ABI_WIN64 1
%else
%define ABI_SYSV 1
%endif

;=============================================================================
; Macros
;=============================================================================

; Load the seven permutation index tables plus the complement mask.
%macro LOAD_CONSTS 0
    VMOVA       ROT1, [family_rot]
    VMOVA       ROT2, [family_rot + TBL_STRIDE]
    VMOVA       ROT3, [family_rot + 2 * TBL_STRIDE]
    VMOVA       BLD0, [build_perm]
    VMOVA       BLD1, [build_perm + TBL_STRIDE]
    VMOVA       BLD2, [build_perm + 2 * TBL_STRIDE]
    VMOVA       BLD3, [build_perm + 3 * TBL_STRIDE]
    VMOVA       COMPL, [complement_mask]
%endmacro

; Nonlinear layer for one column:
;   f = build( column ^ mixed ^ complement ), mixed = rot2 ^ (rot1 & rot3)
; %1 = source column (clobbered: it doubles as the rot3 scratch)
; %2 = linear-mix index register
; %3 = destination f register
; COMPL holds the complement mask.
%macro BOOL_BUILD 3
    VMOVA       %3, %1
    VPERM       SCR4, ROT1, %1
    VPERM       SCR5, ROT2, %1
    VPERM       %1, ROT3, %1
    VTERN       SCR4, SCR5, %1, 0x6C     ; b ^ (a & c), i.e. XOR-AND
    VTERN       %3, SCR4, COMPL, 0x96    ; three-way XOR
    VPERM       %3, %2, %3
%endmacro

; One full round: nonlinear layer, linear mix, per-row rotate, round constant.
; %1 = round index, used to address rc_table.
%macro ROUND 1
    BOOL_BUILD  C0, BLD0, SCR0
    BOOL_BUILD  C1, BLD1, SCR1
    BOOL_BUILD  C2, BLD2, SCR2
    BOOL_BUILD  C3, BLD3, SCR3

    VMOVA       C0, SCR1
    VTERN       C0, SCR2, SCR3, 0x96
    VROTLV      C0, C0, [shiftrows]

    VMOVA       C1, SCR0
    VTERN       C1, SCR2, SCR3, 0x96
    VROTLV      C1, C1, [shiftrows + TBL_STRIDE]

    VMOVA       C2, SCR0
    VTERN       C2, SCR1, SCR3, 0x96
    VROTLV      C2, C2, [shiftrows + 2 * TBL_STRIDE]

    VMOVA       C3, SCR0
    VTERN       C3, SCR1, SCR2, 0x96
    VROTLV      C3, C3, [shiftrows + 3 * TBL_STRIDE]
    VXOR        C3, C3, [rc_table + %1 * RC_STRIDE]
%endmacro

; All rounds unrolled so the round index becomes an immediate.
%macro ALL_ROUNDS 0
%assign round_idx 0
%rep ROUNDS
    ROUND round_idx
%assign round_idx round_idx + 1
%endrep
%endmacro

; state <- permutation(state) with the capacity words fed back from the
; pre-permutation snapshot.
%macro BLOCK_TRANSITION 0
    VMOVA       P0, C0
    VMOVA       P1, C1
    VMOVA       P2, C2
    VMOVA       P3, C3

    ALL_ROUNDS

    VAND        SCR0, P0, [capacity_mask]
    VXOR        C0, C0, SCR0
    VAND        SCR0, P1, [capacity_mask]
    VXOR        C1, C1, SCR0
    VAND        SCR0, P2, [capacity_mask]
    VXOR        C2, C2, SCR0
    VAND        SCR0, P3, [capacity_mask]
    VXOR        C3, C3, SCR0
%endmacro

; XOR one rate block, held in SCR4, into the state columns.
;
; Rate word k lives in column (k & 3), lane (k >> 2), so block words d0..d7 map
; to {d0,d4} -> c0, {d1,d5} -> c1, {d2,d6} -> c2, {d3,d7} -> c3. The mapping is
; pure in-register shuffling: no constant load, and the permutation index
; registers stay untouched for the next block.
%macro RATE_XOR_REG 0
    VSHUF2      SCR0, SCR4, SCR4, 0x00   ; [d0 d1 d2 d3 | d0 d1 d2 d3]
    VSHUF2      SCR1, SCR4, SCR4, 0x11   ; [d4 d5 d6 d7 | d4 d5 d6 d7]
    VUNPCKLD    SCR2, SCR0, SCR1         ; [d0 d4 d1 d5 | d0 d4 d1 d5]
    VUNPCKHD    SCR3, SCR0, SCR1         ; [d2 d6 d3 d7 | d2 d6 d3 d7]
    VXOR        C0{k4}, C0, SCR2
    VSHUFD      SCR0, SCR2, 0x0E         ; [d1 d5 d1 d5 | ...]
    VXOR        C1{k4}, C1, SCR0
    VXOR        C2{k4}, C2, SCR3
    VSHUFD      SCR0, SCR3, 0x0E         ; [d3 d7 d3 d7 | ...]
    VXOR        C3{k4}, C3, SCR0
%endmacro

; Builds the byte mask selecting the valid trailing bytes of the last block.
; %1 = trailing byte count in a 32-bit register (1..RATE_MASK).
; Clobbers rax/rcx and k2.
%macro TAIL_MASK 1
    mov         rax, 1
    mov         ecx, %1
    shl         rax, cl
    dec         rax
    TAIL_KMOV   k2, TAIL_KMOV_GPR
%endmacro

; Rate-lane mask: word lanes 0 and 1 of each column carry rate words.
%macro RATE_LANE_MASK 0
    mov         rax, 0b11
    RATE_KMOV   k4, RATE_KMOV_GPR
%endmacro

;=============================================================================
; void SYM_PERM(void *columns)
;=============================================================================

section .text

global SYM_PERM
SYM_PERM:
%ifdef ABI_WIN64
    mov         r10, rcx                ; columns
%else
    mov         r10, rdi                ; columns
%endif

    LOAD_CONSTS

    VMOVU       C0, [r10]
    VMOVU       C1, [r10 + 32]
    VMOVU       C2, [r10 + 64]
    VMOVU       C3, [r10 + 96]

    ALL_ROUNDS

    VMOVU       [r10], C0
    VMOVU       [r10 + 32], C1
    VMOVU       [r10 + 64], C2
    VMOVU       [r10 + 96], C3

    vzeroupper
    ret

;=============================================================================
; void SYM_ABSORB(void *columns, const uint8_t *data, size_t len)
;=============================================================================
global SYM_ABSORB
SYM_ABSORB:
%ifdef ABI_WIN64
    mov         r10, rcx                ; columns
%else
    mov         r10, rdi                ; columns
    mov         rax, rdx                ; len
    mov         rdx, rsi                ; data
    mov         r8, rax                 ; len
%endif
    mov         r9, r8
    shr         r9, RATE_SHIFT          ; complete blocks
    and         r8d, RATE_MASK          ; trailing bytes

    LOAD_CONSTS

    VMOVU       C0, [r10]
    VMOVU       C1, [r10 + 32]
    VMOVU       C2, [r10 + 64]
    VMOVU       C3, [r10 + 96]

    RATE_LANE_MASK

    test        r9, r9
    jz          .tail

.block_loop:
    BLOCK_TRANSITION
    VMOVU       SCR4, [rdx]
    RATE_XOR_REG

    add         rdx, RATE_BYTES
    dec         r9
    jnz         .block_loop

.tail:
    test        r8d, r8d
    jz          .done

    TAIL_MASK   r8d

    BLOCK_TRANSITION

    VMOVU       SCR4, [ff_bytes]
    VMOVU8      SCR4{k2}, [rdx]          ; valid bytes replace the 0xFF fill
    RATE_XOR_REG

.done:
    VMOVU       [r10], C0
    VMOVU       [r10 + 32], C1
    VMOVU       [r10 + 64], C2
    VMOVU       [r10 + 96], C3

    vzeroupper
    ret

;=============================================================================
; void SYM_HASH(const uint8_t *data, size_t len, uint64_t len_bits, uint8_t *out)
;=============================================================================
global SYM_HASH
SYM_HASH:
%ifdef ABI_WIN64
    mov         r10, rcx                ; data
    mov         r11, r9                 ; out
    mov         r9, rdx
    shr         r9, RATE_SHIFT          ; complete blocks
    and         edx, RATE_MASK          ; trailing bytes
    mov         rcx, r8                 ; keep len_bits for the state init
%else
    mov         r10, rdi                ; data
    mov         r11, rcx                ; out
    mov         rax, rdx                ; len_bits
    mov         r9, rsi
    shr         r9, RATE_SHIFT          ; complete blocks
    and         esi, RATE_MASK
    mov         edx, esi                ; trailing bytes
    mov         rcx, rax                ; keep len_bits for the state init
%endif

    LOAD_CONSTS

    ; Initial state: zero, except the last two state words which carry the
    ; message length in bits.
    VXOR        C0, C0, C0
    VXOR        C1, C1, C1
    VXOR        C2, C2, C2
    VXOR        C3, C3, C3
    mov         rax, rcx
    shr         rax, 32
    INIT_LEN    C2, rcx, ecx             ; low half  -> state word 22
    INIT_LEN    C3, rax, eax             ; high half -> state word 23

    RATE_LANE_MASK

    test        r9, r9
    jz          .tail

.block_loop:
    BLOCK_TRANSITION
    VMOVU       SCR4, [r10]
    RATE_XOR_REG

    add         r10, RATE_BYTES
    dec         r9
    jnz         .block_loop

.tail:
    test        edx, edx
    jz          .final

    TAIL_MASK   edx

    BLOCK_TRANSITION

    VMOVU       SCR4, [ff_bytes]
    VMOVU8      SCR4{k2}, [r10]          ; valid bytes replace the 0xFF fill
    RATE_XOR_REG

.final:
    ALL_ROUNDS
    SQUEEZE     r11

    vzeroupper
    ret
