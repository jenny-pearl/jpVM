#include <stdio.h>
#include <unistd.h>
#include <sys/errno.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>

#include "../jplibc/jp.h"
#include "base.h"

#define MAX_STACK_DEPTH 30

#define JPVM_MAGIC "jpVM\t\b\a\r"

typedef enum {
	OK,
	UNREACHABLE,
	INSTRUCTION_STACK_OVERFLOW,
	INTEGER_PARSE_ERROR,
	SEGMENTATION_FAULT,
	DIVISION_BY_ZERO,
	INCORRECT_FILE_MAGIC,
	SOURCE_FILE_OMITTED,
	INCORRECT_FLAG_USAGE,
	INVALID_SYSCALL_NUMBER,
	CALL_STACK_TOO_DEEP,
} Error;

typedef struct {
	Register* regs;
        Inst* insts;
	int64_t i_top;
	int64_t ip;

	int64_t amount_of_registers_dumped;

	char* source_file;

	int64_t instruction_count;

	int64_t integer_count;
	int64_t* integer_pool;

	int64_t float_count;
	double* float_pool;

	int64_t string_count;
	SS* string_pool;

	int64_t index_of_main_routine;

	int64_t call_stack_indices[MAX_STACK_DEPTH];
	int64_t current_stack_index;
} VM_Context;

int64_t clamp_int(int64_t i1, int64_t i2, int64_t i3);
char* stringify_error(Error error);
void report_compile_error(Error error);
void push_inst_to_vm(VM_Context* vm, Inst inst);
void handle_flags(VM_Context* vm, int argc, char** argv);
void report_init_error(Error error);
void initialize_vm_from_header_and_constant_pool(int fd, VM_Context* vm);
void check_magic(int fd);
void dump_regs(VM_Context* vm);
void dispatch_syscall(VM_Context* vm);

int64_t clamp_int(int64_t i1, int64_t i2, int64_t i3)
{
	i1 = i1 < i2 ? i2 : i1;
	i1 = i1 > i3 ? i3 : i1;

	return i1;
}

void check_magic(int fd)
{
	char buffer[8];
	read(fd, buffer, sizeof(char) * 8);

	if (!cs_n_equal(buffer, JPVM_MAGIC, 8)) {
		report_init_error(INCORRECT_FILE_MAGIC);
		exit(1);
	}
}

void initialize_vm_from_header_and_constant_pool(int fd, VM_Context* vm)
{
	check_magic(fd);

	read(fd, &vm->integer_count, sizeof(int64_t));
	read(fd, &vm->float_count, sizeof(int64_t));
	read(fd, &vm->string_count, sizeof(int64_t));
	read(fd, &vm->instruction_count, sizeof(int64_t));

	read(fd, &vm->index_of_main_routine, sizeof(int64_t));

	vm->integer_pool = malloc(sizeof(int64_t) * vm->integer_count);
	read(fd, vm->integer_pool, sizeof(int64_t) * vm->integer_count);

	vm->float_pool = malloc(sizeof(double) * vm->float_count);
	read(fd, vm->float_pool, sizeof(double) * vm->float_count);

	vm->string_pool = malloc(sizeof(SS) * vm->string_count);
	for (int64_t i = 0; i < vm->string_count; i += 1) {
		read(fd, &vm->string_pool[i].count, sizeof(int64_t));
		vm->string_pool[i].data = malloc(vm->string_pool[i].count * sizeof(char));
		read(fd, vm->string_pool[i].data, sizeof(char) * vm->string_pool[i].count);
		vm->string_pool[i].count -= 1;
	}

	vm->insts = malloc(sizeof(Inst) * vm->instruction_count);
	read(fd, vm->insts, sizeof(Inst) * vm->instruction_count);
	vm->i_top = vm->instruction_count;

	vm->regs = malloc(sizeof(Register) * 256);

	vm->ip = vm->index_of_main_routine;
}

void handle_flags(VM_Context* vm, int argc, char** argv)
{
	for (int64_t i = 0; i < argc; i += 1) {
		if (cs_equal(argv[i], "-i")) {
			vm->source_file = cs_dup(argv[i + 1]);

			if (vm->source_file == 0) {
				report_init_error(SOURCE_FILE_OMITTED);
			}
		} else if (cs_equal(argv[i], "-d")) {
			char* amount = cs_dup(argv[i + 1]);

			if (amount == 0) {
				report_init_error(INCORRECT_FLAG_USAGE);
			}

			SS ss_amount = SS_LIT(amount);

			if (!ss_to_integer(ss_amount, &vm->amount_of_registers_dumped)) {
			       	report_init_error(INTEGER_PARSE_ERROR);
			}
		}
	}
}

char* stringify_opcode(OpCode code)
{
	switch (code) {
	case OP_MOVR: return "OP_MOVR";
	case OP_MOVI: return "OP_MOVI";
	case OP_MOVF: return "OP_MOVF";
	case OP_ADDI: return "OP_ADDI";
	case OP_ADDF: return "OP_ADDF";
	case OP_SUBI: return "OP_SUBI";
	case OP_SUBF: return "OP_SUBF";
	case OP_DIVI: return "OP_DIVI";
	case OP_DIVU: return "OP_DIVU";
	case OP_DIVF: return "OP_DIVF";
	case OP_MULI: return "OP_MULI";
	case OP_MULF: return "OP_MULF";
	case OP_MODI: return "OP_MODI";
	case OP_MODU: return "OP_MODU";
	case OP_SHL: return "OP_SHL";
	case OP_SAR: return "OP_SAR";
	case OP_SLR: return "OP_SLR";
	case OP_CMPI: return "OP_CMPI";
	case OP_CMPU: return "OP_CMPU";
	case OP_CMPF: return "OP_CMPF";
	case OP_OR: return "OP_OR";
	case OP_AND: return "OP_AND";
	case OP_XOR: return "OP_XOR";
	case OP_NOT: return "OP_NOT";
	case OP_JMP: return "OP_JMP";
	case OP_JNZ: return "OP_JNZ";
	case OP_JZ: return "OP_JZ";
	case OP_LOAD: return "OP_LOAD";
	case OP_STORE: return "OP_STORE";
	case OP_I2F: return "OP_I2F";
	case OP_I2U: return "OP_I2U";
	case OP_U2F: return "OP_U2F";
	case OP_U2I: return "OP_U2I";
	case OP_F2I: return "OP_F2I";
	case OP_F2U: return "OP_F2U";
	case OP_LOAD_CONST_I: return "OP_LOAD_CONST_I";
	case OP_LOAD_CONST_F: return "OP_LOAD_CONST_F";
	case OP_LOAD_CONST_STR: return "OP_LOAD_CONST_STR";
	case OP_SYSCALL: return "OP_SYSCALL";
	case OP_CALL: return "OP_CALL";
	case OP_RET: return "OP_RET";
	}
}

char* stringify_error(Error error)
{
	switch (error) {
	case OK: return "OK";
	case UNREACHABLE: return "UNREACHABLE";
	case INSTRUCTION_STACK_OVERFLOW: return "INSTRUCTION_STACK_OVERFLOW";
	case SEGMENTATION_FAULT: return "SEGMENTATION_FAULT";
	case DIVISION_BY_ZERO: return "DIVISION_BY_ZERO";
	case INCORRECT_FILE_MAGIC: return "INCORRECT_FILE_MAGIC";
	case SOURCE_FILE_OMITTED: return "SOURCE_FILE_OMITTED";
	case INCORRECT_FLAG_USAGE: return "INCORRECT_FLAG_USAGE";
	case INTEGER_PARSE_ERROR: return "INTEGER_PARSE_ERROR";
	case INVALID_SYSCALL_NUMBER: return "INVALID_SYSCALL_NUMBER";
	default: UNREACHABLE();
	}
}

void report_init_error(Error error)
{
	printf("ERROR: %s\n", stringify_error(error));

	exit(1);
}

void report_runtime_error(VM_Context vm, Error error)
{
	fprintf(stderr, "%s: Runtime Error at instruction %s at index %lld\nError Code: %s\n",
			vm.source_file, stringify_opcode(vm.insts[vm.ip].code), vm.ip, stringify_error(error));

	exit(1);
}

void push_inst_to_vm(VM_Context* vm, Inst inst)
{
	vm->insts[vm->i_top] = inst;
	vm->i_top += 1;
}

void dump_regs(VM_Context* vm)
{
	int64_t register_amount = clamp_int(vm->amount_of_registers_dumped, 0, 256);

	for (int64_t i = 0; i < register_amount; i += 1) {
		printf("%21lld, %21llu, %27.6lf, %p\n", vm->regs[i].i, vm->regs[i].u, vm->regs[i].f, vm->regs[i].p);
	}
}

void machine_halt(VM_Context* vm, int exit_value)
{
	printf("Instruction Statistics:\n"
			"\tHalted At Instruction Count: %lld\n"
			"\tInstruction: %s\n"
			"\tTotal Instruction Count: %lld\n",
			vm->ip + 1, stringify_opcode(vm->insts[vm->ip].code), vm->i_top);

	dump_regs(vm);

	exit(exit_value);
}

void dispatch_syscall(VM_Context* vm)
{
	switch (vm->regs[0].u) {
	case SYS_EXIT: {
		machine_halt(vm, vm->regs[1].u);
	} break;

	case SYS_WRITE: {
		int err = write(vm->regs[1].i, vm->regs[2].p, vm->regs[3].u * sizeof(char));

		if (err == -1) {
			vm->regs[0].i = -errno;
		}
	} break;

	case SYS_READ: {
		int err = read(vm->regs[1].i, vm->regs[2].p, vm->regs[3].u);

		if (err == -1) {
			vm->regs[0].i = -errno;
		}
	} break;

	case SYS_MMAP: {
		vm->regs[1].p = mmap(vm->regs[1].p, vm->regs[2].u, vm->regs[3].i,
				vm->regs[4].i, vm->regs[5].i, vm->regs[6].u);

		if (vm->regs[1].p == MAP_FAILED) {
			vm->regs[0].i = -errno;
		}
	} break;

	case SYS_MUNMAP: {
		int err = munmap(vm->regs[1].p, vm->regs[2].u);

		if (err != 0) {
			vm->regs[0].i = -errno;
		}
	} break;
	}
}

void munch_insts(VM_Context* vm)
{
	while (vm->ip < vm->i_top) {
		Inst inst = vm->insts[vm->ip];
		switch (inst.code) {
		case OP_SYSCALL: {
			dispatch_syscall(vm);
		} break;

		case OP_MOVR: {
			vm->regs[inst.regs[0]].u = vm->regs[inst.regs[1]].u;
		} break;

		case OP_MOVI: {
			vm->regs[inst.regs[0]].i = inst.imm.i;
		} break;

		case OP_MOVF: {
			vm->regs[inst.regs[0]].f = inst.imm.f;
		} break;

		case OP_ADDI: {
			vm->regs[inst.regs[0]].i =
				vm->regs[inst.regs[1]].i +
				vm->regs[inst.regs[2]].i;
		} break;

		case OP_ADDF: {
			vm->regs[inst.regs[0]].f =
				vm->regs[inst.regs[1]].f +
				vm->regs[inst.regs[2]].f;
		} break;

		case OP_SUBF: {
			vm->regs[inst.regs[0]].f =
				vm->regs[inst.regs[1]].f -
				vm->regs[inst.regs[2]].f;
		} break;

		case OP_SUBI: {
			vm->regs[inst.regs[0]].i =
				vm->regs[inst.regs[1]].i -
				vm->regs[inst.regs[2]].i;
		} break;

		case OP_DIVF: {
			if (vm->regs[inst.regs[2]].i == 0) {
					      report_runtime_error(*vm, DIVISION_BY_ZERO);
				      }

			vm->regs[inst.regs[0]].f =
				vm->regs[inst.regs[1]].f /
				vm->regs[inst.regs[2]].f;
		} break;

		case OP_DIVI: {
			if (vm->regs[inst.regs[2]].i == 0) {
				report_runtime_error(*vm, DIVISION_BY_ZERO);
			}

			vm->regs[inst.regs[0]].i =
				vm->regs[inst.regs[1]].i /
				vm->regs[inst.regs[2]].i;
		} break;

		case OP_DIVU: {
			if (vm->regs[inst.regs[2]].i == 0) {
				report_runtime_error(*vm, DIVISION_BY_ZERO);
			}

			vm->regs[inst.regs[0]].u =
				vm->regs[inst.regs[1]].u /
				vm->regs[inst.regs[2]].u;
		} break;

		case OP_MODI: {
			if (vm->regs[inst.regs[2]].i == 0) {
				report_runtime_error(*vm, DIVISION_BY_ZERO);
			}

			vm->regs[inst.regs[0]].i =
				vm->regs[inst.regs[1]].i %
				vm->regs[inst.regs[2]].i;
		} break;

		case OP_MODU: {
			if (vm->regs[inst.regs[2]].u == 0) {
				report_runtime_error(*vm, DIVISION_BY_ZERO);
			}

			vm->regs[inst.regs[0]].u =
				vm->regs[inst.regs[1]].u %
				vm->regs[inst.regs[2]].u;
		} break;

		case OP_MULI: {
			vm->regs[inst.regs[0]].i =
				vm->regs[inst.regs[1]].i *
				vm->regs[inst.regs[2]].i;
		} break;

		case OP_MULF: {
			vm->regs[inst.regs[0]].f =
				vm->regs[inst.regs[1]].f *
				vm->regs[inst.regs[2]].f;
		} break;

		case OP_SHL: {
			vm->regs[inst.regs[0]].u <<= inst.imm.u & (WORD - 1);
		} break;

		case OP_SAR: {
			vm->regs[inst.regs[0]].i >>= inst.imm.u & (WORD - 1);
		} break;

		case OP_SLR: {
			vm->regs[inst.regs[0]].u >>= inst.imm.u & (WORD - 1);
		} break;

		case OP_CMPI: {
			if (vm->regs[inst.regs[1]].i > vm->regs[inst.regs[2]].i) {
				vm->regs[inst.regs[0]].i = 1;
			} else if (vm->regs[inst.regs[1]].i < vm->regs[inst.regs[2]].i) {
				vm->regs[inst.regs[0]].i = -1;
			} else {
				vm->regs[inst.regs[0]].i = 0;
			}
		} break;

		case OP_CMPU: {
			if (vm->regs[inst.regs[1]].u > vm->regs[inst.regs[2]].u) {
				vm->regs[inst.regs[0]].i = 1;
			} else if (vm->regs[inst.regs[1]].u < vm->regs[inst.regs[2]].u) {
				vm->regs[inst.regs[0]].i = -1;
			} else {
				vm->regs[inst.regs[0]].i = 0;
			}
		} break;

		case OP_CMPF: {
			if (vm->regs[inst.regs[1]].f > vm->regs[inst.regs[2]].f) {
				vm->regs[inst.regs[0]].i = 1;
			} else if (vm->regs[inst.regs[1]].f < vm->regs[inst.regs[2]].f) {
				vm->regs[inst.regs[0]].i = -1;
			} else {
				vm->regs[inst.regs[0]].i = 0;
			}
		} break;

		case OP_OR: {
			vm->regs[inst.regs[0]].u =
				vm->regs[inst.regs[1]].u |
				vm->regs[inst.regs[2]].u;
		} break;

		case OP_AND: {
			vm->regs[inst.regs[0]].u =
				vm->regs[inst.regs[1]].u &
				vm->regs[inst.regs[2]].u;
		} break;

		case OP_XOR: {
			vm->regs[inst.regs[0]].u =
				vm->regs[inst.regs[1]].u ^
				vm->regs[inst.regs[2]].u;
		} break;

		case OP_NOT: {
			vm->regs[inst.regs[0]].u = ~(vm->regs[inst.regs[1]].u);
		} break;

		case OP_JMP: {
			vm->ip = inst.imm.u;
		} continue;

		case OP_JNZ: {
			if (vm->regs[inst.regs[0]].i != 0) {
				vm->ip = inst.imm.u;
				continue;
			}
		} break;

		case OP_JZ: {
			if (vm->regs[inst.regs[0]].i == 0) {
				vm->ip = inst.imm.u;
				continue;
			}
		} break;

		case OP_LOAD: {
			memory_copy(&vm->regs[inst.regs[0]].i,
					vm->regs[inst.regs[1]].p + inst.imm.u * (WORD / CHAR_BIT),
					WORD / CHAR_BIT);
		} break;

		case OP_STORE: {
			memory_copy(vm->regs[inst.regs[1]].p + inst.imm.u * (WORD / CHAR_BIT),
					&vm->regs[inst.regs[0]].i, WORD / CHAR_BIT);
		} break;

		case OP_I2F: {
			double f = vm->regs[inst.regs[0]].i;
			vm->regs[inst.regs[1]].f = f;
		} break;

		case OP_I2U: {
			uint64_t u = vm->regs[inst.regs[0]].i;
			vm->regs[inst.regs[1]].u = u;
		} break;

		case OP_U2F: {
			double f = vm->regs[inst.regs[0]].u;
			vm->regs[inst.regs[1]].f = f;
		} break;

		case OP_U2I: {
			int64_t i = vm->regs[inst.regs[0]].u;
			vm->regs[inst.regs[1]].i = i;
		} break;

		case OP_F2I: {
			int64_t i = vm->regs[inst.regs[0]].f;
			vm->regs[inst.regs[1]].i = i;
		} break;

		case OP_F2U: {
			uint64_t u = vm->regs[inst.regs[0]].f;
			vm->regs[inst.regs[1]].u = u;
		} break;

		case OP_LOAD_CONST_I: {
			vm->regs[inst.regs[0]].i = vm->integer_pool[inst.imm.u];
		} break;

		case OP_LOAD_CONST_F: {
			vm->regs[inst.regs[0]].f = vm->float_pool[inst.imm.u];
		} break;

		case OP_LOAD_CONST_STR: {
			vm->regs[inst.regs[0]].p = vm->string_pool[inst.imm.u].data;
			vm->regs[inst.regs[1]].u = vm->string_pool[inst.imm.u].count;
		} break;

		case OP_CALL: {
			if (vm->current_stack_index >= 30) {
				report_runtime_error(*vm, CALL_STACK_TOO_DEEP);
			}

			vm->call_stack_indices[vm->current_stack_index] = vm->ip;
			vm->current_stack_index += 1;
			vm->ip = inst.imm.i;
		} continue;

		case OP_RET: {
			if (vm->current_stack_index > 0) {
				vm->current_stack_index -= 1;
				vm->ip = vm->call_stack_indices[vm->current_stack_index];
			} else {
				machine_halt(vm, 0);
			}
		} break;
		}
		vm->ip += 1;
	}

	machine_halt(vm, 0);
}

void dump_instructions(VM_Context* vm)
{
	for (int64_t i = 0; i < vm->i_top; i += 1) {
		printf("%s - %u - %u - %u - %d\n", stringify_opcode(vm->insts[i].code),
			       	vm->insts[i].regs[0], vm->insts[i].regs[1],
			       	vm->insts[i].regs[2], vm->insts[i].imm.i);
	}
}

int main(int argc, char** argv)
{
	VM_Context vm = {0};

	handle_flags(&vm, argc, argv);

	int fd = file_open(vm.source_file);

	initialize_vm_from_header_and_constant_pool(fd, &vm);

	munch_insts(&vm);

	dump_regs(&vm);

	return 0;
}
