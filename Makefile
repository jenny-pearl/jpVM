all: jpVM_emu jpVM_asm

jpVM_emu: jpVM_emu.c
	cc jpVM_emu.c -o jpVM_emu -Wall -Wextra -Wno-sign-compare

jpVM_asm: jpVM_asm.c
	cc jpVM_asm.c -o jpVM_asm -Wall -Wextra -Wno-sign-compare # -fsanitize=address -g
