#ifndef BASE_H_
#define BASE_H_

#ifdef PLATFORM
#  if PLATFORM == ARM
#    define BASE_REGISTER_COUNT 256
#  elif PLATFORM == RISCV
#    define BASE_REGISTER_COUNT 32
#  endif
#else
#  define PLATFORM EMULATOR
#  define BASE_REGISTER_COUNT 256
#endif

#define BASE_INSTRUCTION_COUNT 1024

#define WORD 64

typedef union {
	int32_t i;
	float f;
	uint32_t u;
	int32_t p;
} Immediate;

typedef union {
	int64_t i;
	uint64_t u;
	double f;
	char* p;
} Register;

typedef enum : uint8_t {
	OP_SYSCALL,
	OP_MOVR,
	OP_MOVI,
	OP_MOVF,
	OP_ADDI,
	OP_ADDF,
	OP_SUBI,
	OP_SUBF,
	OP_DIVI,
	OP_DIVU,
	OP_DIVF,
	OP_MULI,
	OP_MULF,
	OP_MODI,
	OP_MODU,
	OP_SHL,
	OP_SAR,
	OP_SLR,
	OP_CMPI,
	OP_CMPU,
	OP_CMPF,
	OP_OR,
	OP_AND,
	OP_XOR,
	OP_NOT,
	OP_JMP,
	OP_JNZ,
	OP_JZ,
	OP_LOAD,
	OP_STORE,
	OP_I2F,
	OP_I2U,
	OP_U2F,
	OP_U2I,
	OP_F2I,
	OP_F2U,
	OP_LOAD_CONST_I,
	OP_LOAD_CONST_F,
	OP_LOAD_CONST_STR,
	OP_RET,
	OP_CALL,
} OpCode;

typedef enum : uint8_t {
	SYS_EXIT = 0,
	SYS_WRITE,
	SYS_READ,
	SYS_MMAP,
	SYS_MUNMAP,
	SYS_MPROTECT,
	syscall_count,
} Syscall;

typedef union {
	int64_t raw;

	struct {
		OpCode code;
		uint8_t regs[3];
		Immediate imm;
	};
} Inst;

#endif // BASE_H_
