#include <stdio.h>
#include <float.h>
#include <ctype.h>
#include <string.h>
#include <limits.h>

#include "../jplibc/jp.h"
#include "base.h"

#define FALLTHROUGH
#define ARRAY_LEN(x) (sizeof((x)) / sizeof((x)[0]))

typedef struct {
	int64_t index;
	SS name;
} SymbolRef;

typedef SymbolRef UnboundReference;
typedef SymbolRef LabelLocation;
typedef SymbolRef UnhandledJump;
typedef SymbolRef SubroutineLocation;
typedef SymbolRef CallLocation;

typedef struct {
	SymbolRef* items;
	int64_t capacity;
	int64_t count;
} SymbolRefs;

typedef SymbolRefs UnboundReferences;
typedef SymbolRefs LabelLocations;
typedef SymbolRefs UnhandledJumps;
typedef SymbolRefs SubroutineLocations;
typedef SymbolRefs CallLocations;

typedef struct { int64_t value; SS constant_name; } UnboundConstantInteger;
typedef struct { double value; SS constant_name; } UnboundConstantFloat;
typedef struct { SS value; SS constant_name; } UnboundConstantString;

typedef struct {
	UnboundConstantInteger* items;
	int64_t count;
	int64_t capacity;
} UnboundConstantIntegers;

typedef struct {
	UnboundConstantFloat* items;
	int64_t count;
	int64_t capacity;
} UnboundConstantFloats;

typedef struct {
	UnboundConstantString* items;
	int64_t count;
	int64_t capacity;
} UnboundConstantStrings;

typedef struct {
	SS inst;
	OpCode code;
	int64_t argument_count;
	char* operand_order;
} InstProfile;

typedef struct {
	Inst* items;
	int64_t count;
	int64_t capacity;
} Insts;

typedef struct {
	char* source_file;
	char* output_file;

	Insts insts;

	int64_t index_of_main_routine;

	SubroutineLocations sls;
	CallLocations cls;

	SS current_subroutine_name;

	LabelLocations lls;
	UnhandledJumps ujs;

	UnboundConstantIntegers uci;
	UnboundConstantFloats ucf;
	UnboundConstantStrings ucs;

	UnboundReferences ur;
} Asm_Context;

typedef enum {
	OK,
	INCORRECT_ARGUMENT_USAGE,
	UNKNOWN_FIRST_TOKEN,
	INVALID_IMMEDIATE_FORMAT,
	INVALID_REGISTER_FORMAT,
	INVALID_LOCAL_LABEL,
	INVALID_GLOBAL_LABEL,
	INTEGER_PARSE_ERROR,
	DOUBLE_PARSE_ERROR,
	REGISTER_INDEX_OUT_OF_RANGE,
	IMMEDIATE_VALUE_OUT_OF_RANGE,
	INCORRECT_FLAG_USAGE,
	SOURCE_FILE_OMITTED,
	INVALID_SOURCE_FILE,
	INCORRECT_SOURCE_FILE_FORMAT,
	DUPLICATE_LABEL,
	UNKNOWN_LABEL,
	UNRESOLVED_JUMP_SYMBOL,
	UNRESOLVED_CONSTANT_SYMBOL,
	INVALID_CONSTANT_LABEL,
	INCORRECT_START_TO_SOURCE_FILE,
	UNKNOWN_SECTION,
	UNRESOLVED_SUBROUTINE_SYMBOL,
	ORPHAN_LOCAL_LABEL,
} Error;

void help(char* program);
void report_init_error(Error code);
void handle_flags(Asm_Context* as, int argc, char** argv);
char* stringify_error(Error code);
void report_compile_error(Asm_Context as, char* start_of_source_code, SS static_source,
		Error code, char* extra_message, ...);
Error get_immediate(SS immediate, Inst* inst);
int is_valid_register(SS reg);
Error fetch_register_index(SS string, uint8_t* index);
int is_valid_local_label(SS label);
int is_valid_global_label(SS label);
SS get_rid_of_comment(SS* line);
SS get_operand(SS* code_part);
int is_jump_opcode(OpCode code);
SS extract_label_name(SS* label_line);
void write_header_and_constant_pool_counts(int fd, Asm_Context as);
void resolve_labels_and_jumps(Asm_Context* as);
void resolve_constant_references(Asm_Context* as);
void fetch_constants(SS* static_source, Asm_Context* as, char* start_of_source_code);
void process_file(SS* static_source, Asm_Context* as);
void fetch_instructions_and_labels(SS* static_source, Asm_Context* as, char* start_of_source_code);
void report_linking_error(SS label, Error code);
int is_valid_float(SS float_string);
int is_valid_string(SS string_string);
int constant_name_is_already_used(Asm_Context as, SS constant_name);

int constant_name_is_already_used(Asm_Context as, SS constant_name)
{
	for (int64_t i = 0; i < as.uci.count; i += 1) {
		if (ss_equal(as.uci.items[i].constant_name, constant_name)) {
			return 1;
		}
	}

	for (int64_t i = 0; i < as.ucf.count; i += 1) {
		if (ss_equal(as.ucf.items[i].constant_name, constant_name)) {
			return 1;
		}
	}

	for (int64_t i = 0; i < as.ucs.count; i += 1) {
		if (ss_equal(as.ucs.items[i].constant_name, constant_name)) {
			return 1;
		}
	}

	return 0;
}

int is_valid_string(SS string_string)
{
	if (string_string.count < 2) {
		return 0;
	}

	if (*string_string.data != '"' || string_string.data[string_string.count - 1] != '"') {
		return 0;
	}

	for (int64_t i = 1; i < string_string.count - 1; i += 1) {
		if (string_string.data[i] == '\\') {
			if (i == string_string.count - 2) {
				return 0;
			}

			i += 1;

			switch (string_string.data[i]) {
			case 'n':
			case 't':
			case 'b':
			case 'r':
			case 'a':
			case '\'':
			case '"':
			case '?':
			case '\\':
			case 'f':
			case 'v':
			case '0':
			// later support the \o and \x
				break;
			default:
				return 0;
			}
		} else if (string_string.data[i] == '"') {
			return 0;
		}
	}

	return 1;
}

SS fetch_string(SS string_string)
{
	string_string.data += 1;
	string_string.count -= 2;

	DS final_string = {0};

	for (int64_t i = 0; i < string_string.count; i += 1) {
		if (string_string.data[i] != '\\') {
			da_append(&final_string, string_string.data[i]);
			continue;
		}

		i += 1;

		switch (string_string.data[i]) {
		case 'n': {
			da_append(&final_string, '\n');
		} break;

		case 't': {
			da_append(&final_string, '\t');
		} break;

		case 'b': {
			da_append(&final_string, '\b');
		} break;

		case 'r': {
			da_append(&final_string, '\r');
		} break;

		case 'a': {
			da_append(&final_string, '\a');
		} break;

		case '"': {
			da_append(&final_string, '"');
		} break;

		case '?': {
			da_append(&final_string, '?');
		} break;

		case '\\': {
			da_append(&final_string, '\\');
		} break;

		case 'f': {
			da_append(&final_string, '\f');
		} break;

		case 'v': {
			da_append(&final_string, '\v');
		} break;

		case '0': {
			da_append(&final_string, '\0');
		} break;
		}
	}

	da_append(&final_string, '\0');

	SS final = ss_from_ds(final_string);

	return final;
}

int is_valid_float(SS float_string)
{
	bool found_dot = false;

	if (*float_string.data == '-') {
		if (float_string.count == 1) {
			return 0;
		}

		float_string.data += 1;
		float_string.count -= 1;
	}

	for (int64_t i = 0; i < float_string.count; i += 1) {
		if (float_string.data[i] == '.') {
			if (found_dot) {
				return 0;
			}

			found_dot = true;
		} else if (!isdigit(float_string.data[i])) {
			return 0;
		}
	}

	return 1;
}

void report_linking_error(SS label, Error code)
{
	fprintf(stderr, "Error %s\n\tUndefined reference to %.*s\n",
			stringify_error(code), (int)label.count, label.data);

	exit(1);
}

InstProfile instruction_profile[] = {
	{ .inst = SS_LIT("movr"), .argument_count = 2, .code = OP_MOVR, .operand_order = "rr" },
	{ .inst = SS_LIT("movi"), .argument_count = 2, .code = OP_MOVI, .operand_order = "ri" },
	{ .inst = SS_LIT("movf"), .argument_count = 2, .code = OP_MOVF, .operand_order = "ri" },
	{ .inst = SS_LIT("addi"), .argument_count = 3, .code = OP_ADDI, .operand_order = "rrr" },
	{ .inst = SS_LIT("addf"), .argument_count = 3, .code = OP_ADDF, .operand_order = "rrr" },
	{ .inst = SS_LIT("subi"), .argument_count = 3, .code = OP_SUBI, .operand_order = "rrr" },
	{ .inst = SS_LIT("subf"), .argument_count = 3, .code = OP_SUBF, .operand_order = "rrr" },
	{ .inst = SS_LIT("divi"), .argument_count = 3, .code = OP_DIVI, .operand_order = "rrr" },
	{ .inst = SS_LIT("divu"), .argument_count = 3, .code = OP_DIVU, .operand_order = "rrr" },
	{ .inst = SS_LIT("divf"), .argument_count = 3, .code = OP_DIVF, .operand_order = "rrr" },
	{ .inst = SS_LIT("muli"), .argument_count = 3, .code = OP_MULI, .operand_order = "rrr" },
	{ .inst = SS_LIT("mulf"), .argument_count = 3, .code = OP_MULF, .operand_order = "rrr" },
	{ .inst = SS_LIT("modi"), .argument_count = 3, .code = OP_MODI, .operand_order = "rrr" },
	{ .inst = SS_LIT("modu"), .argument_count = 3, .code = OP_MODU, .operand_order = "rrr" },
	{ .inst = SS_LIT("shl"), .argument_count =  2, .code = OP_SHL, .operand_order = "rri" },
	{ .inst = SS_LIT("sar"), .argument_count =  2, .code = OP_SAR, .operand_order = "rri" },
	{ .inst = SS_LIT("slr"), .argument_count =  2, .code = OP_SLR, .operand_order = "rri" },
	{ .inst = SS_LIT("cmpi"), .argument_count = 3, .code = OP_CMPI, .operand_order = "rrr" },
	{ .inst = SS_LIT("cmpu"), .argument_count = 3, .code = OP_CMPU, .operand_order = "rrr" },
	{ .inst = SS_LIT("cmpf"), .argument_count = 3, .code = OP_CMPF, .operand_order = "rrr" },
	{ .inst = SS_LIT("or"), .argument_count =  3, .code = OP_OR, .operand_order = "rrr" },
	{ .inst = SS_LIT("and"), .argument_count = 3, .code = OP_AND, .operand_order = "rrr" },
	{ .inst = SS_LIT("xor"), .argument_count = 3, .code = OP_XOR, .operand_order = "rrr" },
	{ .inst = SS_LIT("not"), .argument_count = 2, .code = OP_NOT, .operand_order = "rr" },
	{ .inst = SS_LIT("jmp"), .argument_count = 1, .code = OP_JMP, .operand_order = "l" },
	{ .inst = SS_LIT("jnz"), .argument_count = 2, .code = OP_JNZ, .operand_order = "rl" },
	{ .inst = SS_LIT("jz"), .argument_count = 2, .code = OP_JZ, .operand_order = "rl" },
	{ .inst = SS_LIT("load"), .argument_count = 3, .code = OP_LOAD, .operand_order = "rri" },
	{ .inst = SS_LIT("store"), .argument_count = 3, .code = OP_STORE, .operand_order = "rri" },
	/* { .inst = SS_LIT("alloc"), .argument_count = 2, .code = OP_ALLOC, .operand_order = "rr" }, */
	/* { .inst = SS_LIT("dealloc"), .argument_count = 1, .code = OP_DEALLOC , .operand_order = "r" }, */
	{ .inst = SS_LIT("i2f"), .argument_count = 2, .code = OP_I2F, .operand_order = "rr" },
	{ .inst = SS_LIT("i2u"), .argument_count = 2, .code = OP_I2U, .operand_order = "rr" },
	{ .inst = SS_LIT("u2f"), .argument_count = 2, .code = OP_U2F, .operand_order = "rr" },
	{ .inst = SS_LIT("u2i"), .argument_count = 2, .code = OP_U2I, .operand_order = "rr" },
	{ .inst = SS_LIT("f2i"), .argument_count = 2, .code = OP_F2I, .operand_order = "rr" },
	{ .inst = SS_LIT("f2u"), .argument_count = 2, .code = OP_F2U, .operand_order = "rr" },
	{ .inst = SS_LIT("lci"), .argument_count = 2, .code = OP_LOAD_CONST_I, .operand_order = "rc" },
	{ .inst = SS_LIT("lcf"), .argument_count = 2, .code = OP_LOAD_CONST_F, .operand_order = "rc" },
	{ .inst = SS_LIT("lcstr"), .argument_count = 3, .code = OP_LOAD_CONST_STR, .operand_order = "rrc" },
	{ .inst = SS_LIT("call"), .argument_count = 1, .code = OP_CALL, .operand_order = "g" },
	{ .inst = SS_LIT("ret"), .argument_count = 0, .code = OP_RET, .operand_order = "" },
	{ .inst = SS_LIT("syscall"), .argument_count = 0, .code = OP_SYSCALL, .operand_order = "" },
};

void resolve_constant_references(Asm_Context* as)
{
	for (int64_t i = 0; i < as->ur.count; i += 1) {
		bool found_reference = false;
		switch (as->insts.items[as->ur.items[i].index].code) {
		case OP_LOAD_CONST_I: {
			for (int64_t j = 0; !found_reference && j < as->uci.count; j += 1) {
				if (ss_equal(as->uci.items[j].constant_name, as->ur.items[i].name)) {
					found_reference = true;
					as->insts.items[as->ur.items[i].index].imm.u = j;
				}
			}
		} break;

		case OP_LOAD_CONST_F: {
			for (int64_t j = 0; !found_reference && j < as->ucf.count; j += 1) {
				if (ss_equal(as->ucf.items[j].constant_name, as->ur.items[i].name)) {
					found_reference = true;
					as->insts.items[as->ur.items[i].index].imm.u = j;
				}
			}
		} break;

		case OP_LOAD_CONST_STR: {
			for (int64_t j = 0; !found_reference && j < as->ucs.count; j += 1) {
				if (ss_equal(as->ucs.items[j].constant_name, as->ur.items[i].name)) {
					found_reference = true;
					as->insts.items[as->ur.items[i].index].imm.u = j;
				}
			}
		} break;

		default: {
			UNREACHABLE();
		} break;
		}

		if (!found_reference) {
			report_linking_error(as->ur.items[i].name, UNRESOLVED_CONSTANT_SYMBOL);
		}
	}
}

void resolve_labels_and_jumps(Asm_Context* as)
{
	for (int64_t j = 0; j < as->ujs.count; j += 1) {
		bool label_found = false;
		for (int64_t i = 0; !label_found && i < as->lls.count; i += 1) {
			if (ss_equal(as->lls.items[i].name, as->ujs.items[j].name)) {
				as->insts.items[as->ujs.items[j].index].imm.u = as->lls.items[i].index;
				label_found = true;
			}
		}

		if (!label_found) {
			report_linking_error(as->ujs.items[j].name, UNRESOLVED_JUMP_SYMBOL);
		}
	}
}

void resolve_subroutines_and_calls(Asm_Context* as)
{
	for (int64_t j = 0; j < as->cls.count; j += 1) {
		bool routine_found = false;
		for (int64_t i = 0; !routine_found && i < as->sls.count; i += 1) {
			if (ss_equal(as->sls.items[i].name, as->cls.items[j].name)) {
				as->insts.items[as->cls.items[j].index].imm.i = as->sls.items[i].index;
				routine_found = true;
			}
		}

		if (!routine_found) {
			report_linking_error(as->cls.items[j].name, UNRESOLVED_SUBROUTINE_SYMBOL);
		}
	}
}

void write_header_and_constant_pool_counts(int fd, Asm_Context as)
{
	write(fd, "jpVM\t\b\a\r", 8);

	write(fd, &as.uci.count, sizeof(int64_t));
	write(fd, &as.ucf.count, sizeof(int64_t));
	write(fd, &as.ucs.count, sizeof(int64_t));
	write(fd, &as.insts.count, sizeof(int64_t));

	write(fd, &as.index_of_main_routine, sizeof(int64_t));

	for (int64_t i = 0; i < as.uci.count; i += 1) {
		write(fd, &as.uci.items[i].value, sizeof(int64_t));
	}

	for (int64_t i = 0; i < as.ucf.count; i += 1) {
		write(fd, &as.ucf.items[i].value, sizeof(double));
	}

	for (int64_t i = 0; i < as.ucs.count; i += 1) {
		write(fd, &as.ucs.items[i].value.count, sizeof(int64_t));
		write(fd, as.ucs.items[i].value.data, sizeof(char) * as.ucs.items[i].value.count);
	}
}

SS extract_label_name(SS* label_line)
{
	SS label_name = tokenize_by_delimiter(label_line, ':');
	strip_ss(&label_name);

	return label_name;
}

int is_load_const_opcode(OpCode code)
{
	return code == OP_LOAD_CONST_I || code == OP_LOAD_CONST_F || code == OP_LOAD_CONST_STR;
}

int is_jump_opcode(OpCode code)
{
        return code == OP_JMP || code == OP_JNZ || code == OP_JZ;
}

void help(char* program)
{
	fprintf(stderr, "Usage:\n\t%s -i [input_file] -o (output_file)\n", program);

	exit(1);
}

void report_init_error(Error code)
{
	fprintf(stderr, "%s\n", stringify_error(code));
}

void handle_flags(Asm_Context* as, int argc, char** argv)
{
	for (int64_t i = 0; i < argc; i += 1) {
		if (cs_equal(argv[i], "-i")) {
			as->source_file = cs_dup(argv[i + 1]);
		} else if (cs_equal(argv[i], "-o")) {
			as->output_file = cs_dup(argv[i + 1]);
		}
	}

	if (as->source_file == 0) {
		report_init_error(SOURCE_FILE_OMITTED);
		help(argv[0]);
	}

	if (as->output_file == 0) {
		if (ss_ends_with(SS_LIT(as->source_file), SS_LIT(".jpasm"))) {
                        as->output_file = cs_dup(as->source_file);
			as->output_file[strlen(as->output_file) - 5] = '\0';
		} else {
                        report_init_error(INCORRECT_SOURCE_FILE_FORMAT);
                        exit(1);
                }
	}
}

char* stringify_error(Error code)
{
	switch (code) {
	case OK: return "OK";
	case INCORRECT_ARGUMENT_USAGE: return "INCORRECT_ARGUMENT_USAGE";
	case UNKNOWN_FIRST_TOKEN: return "UNKNOWN_FIRST_TOKEN";
	case INVALID_REGISTER_FORMAT: return "INVALID_REGISTER_FORMAT";
	case INVALID_IMMEDIATE_FORMAT: return "INVALID_IMMEDIATE_FORMAT";
	case INTEGER_PARSE_ERROR: return "INTEGER_PARSE_ERROR";
	case DOUBLE_PARSE_ERROR: return "DOUBLE_PARSE_ERROR";
	case REGISTER_INDEX_OUT_OF_RANGE: return "REGISTER_INDEX_OUT_OF_RANGE";
	case IMMEDIATE_VALUE_OUT_OF_RANGE: return "IMMEDIATE_VALUE_OUT_OF_RANGE";
	case INCORRECT_FLAG_USAGE: return "INCORRECT_FLAG_USAGE";
	case SOURCE_FILE_OMITTED: return "SOURCE_FILE_OMITTED";
	case INVALID_SOURCE_FILE: return "INVALID_SOURCE_FILE";
        case INCORRECT_SOURCE_FILE_FORMAT: return "INCORRECT_SOURCE_FILE_FORMAT";
	case DUPLICATE_LABEL: return "DUPLICATE_LABEL";
	case UNKNOWN_LABEL: return "UNKNOWN_LABEL";
	case UNRESOLVED_JUMP_SYMBOL: return "UNRESOLVED_JUMP_SYMBOL";
	case UNRESOLVED_CONSTANT_SYMBOL: return "UNRESOLVED_CONSTANT_SYMBOL";
	case INVALID_CONSTANT_LABEL: return "INVALID_CONSTANT_LABEL";
	case INCORRECT_START_TO_SOURCE_FILE: return "INCORRECT_START_TO_SOURCE_FILE";
	case UNKNOWN_SECTION: return "UNKNOWN_SECTION";
	case UNRESOLVED_SUBROUTINE_SYMBOL: return "UNRESOLVED_SUBROUTINE_SYMBOL";
	case ORPHAN_LOCAL_LABEL: return "ORPHAN_LOCAL_LABEL";
	case INVALID_LOCAL_LABEL: return "INVALID_LOCAL_LABEL";
	case INVALID_GLOBAL_LABEL: return "INVALID_GLOBAL_LABEL";
	}
}

void report_compile_error(Asm_Context as, char* indexer_from_start, SS source_code,
			Error code, char* extra_message, ...)
{
	char* error_line_end = source_code.data - 2;
	char* error_line_start = indexer_from_start;

	int64_t line_number = 1;
	int64_t column_number = 0;

	while (error_line_start != error_line_end) {
		if (*error_line_start == '\n') {
			line_number += 1;
			column_number = 0;
		}

		error_line_start += 1;
		column_number += 1;
	}

	error_line_start -= 2;

	while (*error_line_start != '\n' && error_line_start != indexer_from_start) {
		error_line_start -= 1;
	}

	if (*error_line_start == '\n') {
		error_line_start += 1;
	}

	fprintf(stderr, "%s:%lld:%lld Error: %s\n", as.source_file, line_number,
			column_number, stringify_error(code));

	va_list args;
	va_start(args, extra_message);

	vfprintf(stderr, extra_message, args);

	va_end(args);

	fprintf(stderr, "\t\"%.*s\"\n", (int)(error_line_end - error_line_start + 1), error_line_start);

	exit(1);
}

Error get_immediate(SS immediate, Inst* inst)
{
	double di = 0;
	int64_t ii = 0;

	switch (inst->code) {
	case OP_MOVI: FALLTHROUGH
	case OP_LOAD: FALLTHROUGH
	case OP_STORE: {
		if (!ss_to_integer(immediate, &ii)) return INTEGER_PARSE_ERROR;
		if (ii > INT_MAX || ii < INT_MIN) return IMMEDIATE_VALUE_OUT_OF_RANGE;

		inst->imm.i = ii;

		return OK;
	} break;

	case OP_SHL: FALLTHROUGH
	case OP_SAR: FALLTHROUGH
	case OP_SLR: {
		if (!ss_to_integer(immediate, &ii)) return INTEGER_PARSE_ERROR;
		if (ii > UINT_MAX || ii < 0) return IMMEDIATE_VALUE_OUT_OF_RANGE;

		inst->imm.u = ii;

		return OK;
	} break;

	case OP_MOVF: {
		if (!ss_to_double(immediate, &di)) return DOUBLE_PARSE_ERROR;
		if (di > FLT_MAX || di < FLT_MIN) return IMMEDIATE_VALUE_OUT_OF_RANGE;

		inst->imm.f = di;

		return OK;
	} break;

	default:
		UNREACHABLE();
	}

	return OK;
}

int is_valid_register(SS reg)
{
	if (reg.data[0] != 'x') {
		return 0;
	}

	reg.data += 1;
	reg.count -= 1;

	if (reg.count <= 0) {
		return 0;
	}

        for (int64_t i = 0; i < reg.count; i += 1) {
                if (!isdigit(reg.data[i])) {
                        return 0;
                }
        }

	return 1;
}

Error fetch_register_index(SS string, uint8_t* index)
{
	string.data += 1;
	string.count -= 1;

	int64_t temp;
	if (!ss_to_integer(string, &temp)) return INTEGER_PARSE_ERROR;

	if (0 > temp || temp >= BASE_REGISTER_COUNT) {
		return REGISTER_INDEX_OUT_OF_RANGE;
	}

	*index = temp;

	return OK;
}

int is_valid_local_label(SS label)
{
	if (label.data[label.count - 1] != ':') {
		return 0;
	}

	SS label_name = tokenize_by_delimiter(&label, ':');
	strip_ss(&label_name);

	if (label_name.data[0] != '.') {
		return 0;
	}

	return 1;
}

SS get_rid_of_comment(SS* line)
{
	SS code_part = tokenize_by_delimiter(line, ';');
	strip_ss(&code_part);
	return code_part;
}

SS get_operand(SS* code_part)
{
	SS operand = tokenize_by_delimiter(code_part, ',');
	strip_ss(&operand);

	return operand;
}

void process_file(SS* static_source, Asm_Context* as)
{
	char* start_of_source_code = static_source->data;

	while (static_source->count > 0) {
		SS line = tokenize_by_delimiter(static_source, '\n');
		SS section = tokenize_by_delimiter(&line, ' ');

		if (!ss_equal(section, SS_LIT("section"))) {
			report_compile_error(*as, start_of_source_code,
				*static_source, INCORRECT_START_TO_SOURCE_FILE,
				"Incorrect start to file. Start with either"
				"\"section text\" or \"section data\"");
		}

		strip_ss(&line);

		if (ss_equal(line, SS_LIT("text"))) {
			fetch_instructions_and_labels(static_source, as, start_of_source_code);
			fetch_constants(static_source, as, start_of_source_code);
		} else if (ss_equal(line, SS_LIT("data"))) {
			fetch_constants(static_source, as, start_of_source_code);
			fetch_instructions_and_labels(static_source, as, start_of_source_code);
		} else {
			report_compile_error(*as, start_of_source_code, *static_source, UNKNOWN_SECTION,
					"There are only sections \"text\" and \"data\".");
		}
	}
}

void fetch_constants(SS* static_source, Asm_Context* as, char* start_of_source_code)
{
	while (static_source->count > 0) {
		SS line = tokenize_by_delimiter(static_source, '\n');

		SS constant_part = get_rid_of_comment(&line);

		SS constant_label = tokenize_by_delimiter(&constant_part, ' ');

		if (!is_valid_global_label(constant_label)) {
			report_compile_error(*as, start_of_source_code,
				*static_source, INVALID_CONSTANT_LABEL,
				"The constants should have a valid global label name to reference later.");
		}

		SS constant_name = extract_label_name(&constant_label);

		if (constant_name_is_already_used(*as, constant_name)) {
			report_compile_error(*as, start_of_source_code,
				       	*static_source, DUPLICATE_LABEL,
					"Duplication of the name of a constant value.");
		}

		strip_ss(&constant_part);
		SS constant_value = constant_part;

		if (is_valid_hex(constant_value)) {
			int64_t value = 0;
			ss_to_hex(constant_value, &value);

			UnboundConstantInteger uci = {
				.value = value,
				.constant_name = constant_name,
			};

			da_append(&as->uci, uci);
		} else if (is_valid_integer(constant_value)) {
			int64_t value = 0;
			ss_to_integer(constant_value, &value);

			UnboundConstantInteger uci = {
				.value = value,
				.constant_name = constant_name,
			};

			da_append(&as->uci, uci);
		} else if (is_valid_float(constant_value)) {
			double value = 0;
			ss_to_double(constant_value, &value);

			UnboundConstantFloat ucf = {
				.value = value,
				.constant_name = constant_name,
			};

			da_append(&as->ucf, ucf);
		} else if (is_valid_string(constant_value)) {
			UnboundConstantString ucs = {
				.value = fetch_string(constant_value),
				.constant_name = constant_name,
			};

			da_append(&as->ucs, ucs);
		}
	}
}

int is_valid_global_label(SS label)
{
	strip_ss(&label);

	if (label.data[label.count - 1] != ':') {
		return 0;
	}

	SS label_name = tokenize_by_delimiter(&label, ':');
	strip_ss(&label_name);

	for (int64_t i = 0; i < label_name.count; i += 1) {
		if (!isalpha(label_name.data[i]) && label_name.data[i] != '_') {
			return 0;
		}
	}

	return 1;
}

void fetch_instructions_and_labels(SS* static_source, Asm_Context* as, char* start_of_source_code)
{
	while (static_source->count > 0) {
		SS line = tokenize_by_delimiter(static_source, '\n');

		SS operand = {0};
		Inst inst = {0};

		SS code_part = get_rid_of_comment(&line);

		SS first_token = tokenize_by_delimiter(&code_part, ' ');

		if (ss_equal(first_token, SS_LIT("section"))) {
			SS copy = code_part;
			strip_ss(&copy);

			if (ss_equal(copy, SS_LIT("data"))) {
				return;
			}
		}

		int64_t argument_count_for_instruction = -1;
		int64_t instruction_index_in_profile_array = -1;

		for (int64_t i = 0; i < ARRAY_LEN(instruction_profile); i += 1) {
			if (ss_equal(first_token, instruction_profile[i].inst)) {
				instruction_index_in_profile_array = i;
				argument_count_for_instruction = instruction_profile[i].argument_count;
				inst.code = instruction_profile[i].code;
				break;
			}
		}

		if (instruction_index_in_profile_array == -1) {
			if (is_valid_global_label(first_token)) {
				operand = extract_label_name(&first_token);

				if (ss_equal(operand, SS_LIT("Main"))) {
					as->index_of_main_routine = as->insts.count;
				}

				SubroutineLocation sl = {
					.name = operand,
					.index = as->insts.count,
				};

				for (int64_t i = 0; i < as->sls.count; i += 1) {
					if (ss_equal(sl.name, as->sls.items[i].name)) {
						report_compile_error(*as, start_of_source_code,
								*static_source, DUPLICATE_LABEL,
								"Duplication of a label.");
					}
				}

				as->current_subroutine_name = sl.name;

				da_append(&as->sls, sl);

				continue;
			} else if (is_valid_local_label(first_token)) {
				if (as->current_subroutine_name.count == 0) {
					report_compile_error(*as, start_of_source_code,
							*static_source, ORPHAN_LOCAL_LABEL,
							"The local label should"
							"have a global label above it.");
				}

				operand = extract_label_name(&first_token);

				DS temp_current_subroutine = ds_from_ss(as->current_subroutine_name);

				append_ss_to_ds(&temp_current_subroutine, operand);

				LabelLocation ll = {
					.name = ss_from_ds(temp_current_subroutine),
					.index = as->insts.count,
				};

				for (int64_t i = 0; i < as->lls.count; i += 1) {
					if (ss_equal(ll.name, as->lls.items[i].name)) {
						report_compile_error(*as, start_of_source_code,
								*static_source, DUPLICATE_LABEL,
								"Duplication of a label.");
					}
				}

				da_append(&as->lls, ll);

				continue;
			}

			report_compile_error(*as, start_of_source_code,
					*static_source, UNKNOWN_FIRST_TOKEN,
					"Unknown token to start a line.");
		}

		int64_t register_count = 0;

		for (int64_t i = 0; i < argument_count_for_instruction; i += 1) {
			operand = get_operand(&code_part);

			switch (instruction_profile[instruction_index_in_profile_array].operand_order[i]) {
			case 'r': {
				if (!is_valid_register(operand)) {
					report_compile_error(*as, start_of_source_code,
						*static_source, INVALID_REGISTER_FORMAT,
						"The argument %d \"%.*s\" is not a valid register.",
						i, (int)operand.count, operand.data);
				}

				Error code = fetch_register_index(operand, &inst.regs[register_count]);

				if (code != OK) {
					report_compile_error(*as, start_of_source_code,
						*static_source, code,
						"Invalid register index.");
				}

				register_count += 1;
			} break;

			case 'i': {
				Error code = get_immediate(operand, &inst);

				if (code != OK) {
					report_compile_error(*as, start_of_source_code,
						*static_source, code,
						"The argument %d \"%.*s\" is not a valid immediate.",
						i, (int)operand.count, operand.data);
				}
			} break;

			case 'l': {
				DS actual_label = ds_from_ss(as->current_subroutine_name);
				append_ss_to_ds(&actual_label, operand);

				UnhandledJump uj = {
					.name = ss_from_ds(actual_label),
					.index = as->insts.count,
				};

				da_append(&as->ujs, uj);
			} break;

			case 'g': {
				CallLocation cl = {
					.name = operand,
					.index = as->insts.count,
				};

				da_append(&as->cls, cl);
			} break;

			case 'c': {
				UnboundReference ur = {
					.name = operand,
					.index = as->insts.count,
				};

				da_append(&as->ur, ur);
			} break;
			}
		}

		da_append(&as->insts, inst);
	}
}

int main(int argc, char** argv)
{
	Asm_Context as = {0};

	handle_flags(&as, argc, argv);

	int fd = file_open(as.source_file);

	if (fd == -1) {
		report_init_error(INVALID_SOURCE_FILE);
		help(argv[0]);
	}

	DS asm_source = {0};
	read_file_to_string(fd, &asm_source);

	file_close(fd);

	SS static_source = ss_from_ds(asm_source);

	process_file(&static_source, &as);
	resolve_labels_and_jumps(&as);
	resolve_subroutines_and_calls(&as);
	resolve_constant_references(&as);

	fd = file_open(as.output_file,
			.write = true,
			.truncate_file = true,
			.create_if_doesnt_exist = true);

	write_header_and_constant_pool_counts(fd, as);
        write(fd, as.insts.items, sizeof(Inst) * as.insts.count);

        file_close(fd);

	return 0;
}
