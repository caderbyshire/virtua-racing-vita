/* Packed at build time from the verified Virtua Racing polygon ROM. */
.section .rodata.vr_model_positions,"a",%progbits
.balign 16
.global vr_packed_model_positions
.type vr_packed_model_positions,%object
vr_packed_model_positions:
.incbin "vr-model-positions.bin"
.size vr_packed_model_positions, .-vr_packed_model_positions
.section .note.GNU-stack,"",%progbits
