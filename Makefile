# ──────────── #
# ── COLORS ── #
# ──────────── #

NC    				= \033[0m
RED     			= \033[0;31m
GREEN   			= \033[0;32m
YELLOW  			= \033[0;33m
BLUE    			= \033[0;34m
MAGENTA 			= \033[0;35m
CYAN    			= \033[0;36m
WHITE   			= \033[0;37m
INV_RED  			= \033[7;31m
INV_GREEN	  		= \033[7;32m
INV_YELLOW  		= \033[7;33m
INV_BLUE  			= \033[7;34m
INV_MAGENTA			= \033[7;35m
INV_CYAN			= \033[7;36m
INV_WHITE			= \033[7;37m
BG_CYAN				= \033[40m
FG_YELLOW			= \033[89m
COUNTER 			= 0

# ─────────── #
# ── FLAGS ── #
# ─────────── #

NAME				= 42sh
CC					= clang

# -O2 con la información de depuración, para que las trazas de valgrind sigan teniendo líneas.
# DWARF 4 y no el 5 que clang usa por defecto desde la versión 14: valgrind 3.18 (el de Ubuntu
# 22.04) no sabe leer el 5 y abandona con "Possibly corrupted debuginfo file". Para depurar con
# gdb paso a paso: make re FLAGS="-Wall -Wextra -Werror -g -gdwarf-4 -O0"
FLAGS				= -Wall -Wextra -Werror -g -gdwarf-4 -O2

# Toda la memoria del shell pasa por src/internal/memory.c, que termina como el xmalloc de bash
# si no hay
MEMORY_WRAP			= -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=strdup,--wrap=strndup

# ───────────────── #
# ── DIRECTORIES ── #
# ───────────────── #

INC_DIR				= $(shell find inc -type d | sed 's/^/-I/')
BLD_DIR				= build/
OBJ_DIR				= $(BLD_DIR)obj/
SRC_DIR				= src/

# ─────────── #
# ── FILES ── #
# ─────────── #

SRCS	=	main.c											\
															\
			internal/alias.c								\
			internal/builtin.c								\
			internal/cleanup.c								\
			internal/descriptor.c							\
			internal/dirs.c									\
			internal/dynamic.c								\
			internal/error.c								\
			internal/hash.c									\
			internal/localization.c						\
			internal/mail.c									\
			internal/memory.c								\
			internal/options.c								\
			internal/sandbox.c								\
			internal/positional.c							\
			internal/shell.c								\
			internal/startup.c							\
			internal/trap.c									\
			internal/variable.c								\
															\
			terminal/input.c								\
			terminal/signal.c								\
			terminal/readinput/readinput.c					\
			terminal/readinput/modes/dumb.c					\
			terminal/readinput/modes/readline.c				\
			terminal/readinput/modes/vi.c					\
			terminal/readinput/common/display.c				\
			terminal/readinput/common/history_expansion.c	\
			terminal/readinput/common/history_search.c		\
			terminal/readinput/common/history.c				\
			terminal/readinput/common/history_file.c		\
			terminal/readinput/common/keys.c				\
			terminal/readinput/common/killring.c			\
			terminal/readinput/common/prompt.c				\
			terminal/readinput/common/termcaps.c			\
			terminal/readinput/common/terminfo.c			\
			terminal/readinput/common/undo.c				\
			terminal/readinput/completion/candidates.c		\
			terminal/readinput/completion/complete.c			\
			terminal/readinput/completion/programmable.c	\
			terminal/readinput/completion/context.c			\
															\
			parser/lexer/construct.c						\
			parser/lexer/context.c							\
			parser/lexer/heredoc.c							\
			parser/lexer/input.c							\
			parser/lexer/lexer.c							\
			parser/lexer/operator.c							\
			parser/lexer/text.c								\
			parser/lexer/token.c							\
			parser/lexer/word.c								\
			parser/parser/ast.c								\
			parser/parser/conditional.c						\
			parser/parser/command.c							\
			parser/parser/compound.c						\
			parser/parser/list.c							\
			parser/parser/parser.c							\
			parser/parser/substitution.c					\
															\
			executor/assign.c								\
			executor/compound.c								\
			executor/condition.c							\
			executor/conditional.c							\
			executor/coproc.c								\
			executor/execute.c								\
			executor/function.c								\
			executor/jobcontrol.c							\
			executor/jobs.c									\
			executor/pipeline.c								\
			executor/print.c								\
			executor/process.c								\
			executor/redirect.c								\
			executor/saved.c								\
			executor/search.c								\
			executor/simple.c								\
			executor/time.c									\
			executor/words.c									\
			executor/xtrace.c								\
															\
			expansion/arithmetic.c							\
			expansion/brace.c								\
			expansion/expand.c								\
			expansion/operator.c							\
			expansion/parameter.c							\
			expansion/tilde.c								\
			expansion/transform.c							\
			expansion/glob.c								\
			expansion/pattern.c								\
			expansion/substitution.c						\
															\
			builtins/42sh/banner.c							\
			builtins/42sh/builtin.c							\
			builtins/42sh/declare.c							\
			builtins/42sh/dirs.c							\
			builtins/42sh/disown.c							\
			builtins/42sh/enable.c							\
			builtins/42sh/help.c							\
			builtins/42sh/compgen.c							\
			builtins/42sh/complete.c						\
			builtins/42sh/history.c							\
			builtins/42sh/let.c								\
			builtins/42sh/local.c							\
			builtins/42sh/logout.c							\
			builtins/42sh/mapfile.c							\
			builtins/42sh/popd.c							\
			builtins/42sh/pushd.c							\
			builtins/42sh/shopt.c							\
			builtins/42sh/suspend.c							\
			builtins/regular/alias.c						\
			builtins/regular/bg.c							\
			builtins/regular/caller.c						\
			builtins/regular/cd.c							\
			builtins/regular/command.c						\
			builtins/regular/echo.c							\
			builtins/regular/false.c						\
			builtins/regular/fc.c							\
			builtins/regular/fg.c							\
			builtins/regular/getopts.c						\
			builtins/regular/hash.c							\
			builtins/regular/jobs.c							\
			builtins/regular/kill.c							\
			builtins/regular/printf.c						\
			builtins/regular/pwd.c							\
			builtins/regular/read.c							\
			builtins/regular/test.c							\
			builtins/regular/true.c							\
			builtins/regular/type.c							\
			builtins/regular/ulimit.c						\
			builtins/regular/umask.c						\
			builtins/regular/unalias.c						\
			builtins/regular/wait.c							\
			builtins/special/break.c						\
			builtins/special/continue.c						\
			builtins/special/dot.c							\
			builtins/special/dots.c							\
			builtins/special/eval.c							\
			builtins/special/exec.c							\
			builtins/special/exit.c							\
			builtins/special/export.c						\
			builtins/special/readonly.c						\
			builtins/special/return.c						\
			builtins/special/set.c							\
			builtins/special/shift.c						\
			builtins/special/times.c						\
			builtins/special/trap.c							\
			builtins/special/unset.c						\
															\
			utils/array.c									\
			utils/getopt.c									\
			utils/key_value.c								\
			utils/paths.c									\
			utils/str.c										\
			utils/temp.c									\
			utils/times.c									\
			utils/users.c									\

# ───────────────────────────────────────────────────────────── #
# ─────────────────────────── RULES ─────────────────────────── #
# ───────────────────────────────────────────────────────────── #

all: _show_title
$(NAME): _show_title

SRC_PATHS	= $(addprefix $(SRC_DIR), $(SRCS))
OBJS		= $(SRCS:%.c=$(OBJ_DIR)%.o)
DEPS		= $(OBJS:.o=.d)
-include $(DEPS)

_compile: $(OBJS)
	@$(MAKE) -s _hide_cursor
#	Create folder
	@mkdir -p $(BLD_DIR)

#	Compile
	@printf "\r%50s\r\t$(CYAN)Compiling... $(YELLOW)$(NAME)$(NC)"
	@$(CC) $(FLAGS) $(LDFLAGS) $(MEMORY_WRAP) $(INC_DIR) $(OBJS) -o $(NAME)
	@printf "\r%50s\r\t$(CYAN)Compiled    $(GREEN)✓ $(YELLOW)$(NAME)$(NC)\n"

	@$(MAKE) -s _progress; printf "\n"
	@$(MAKE) -s _show_cursor

# ───────────── #
# ── OBJECTS ── #
# ───────────── #

$(OBJ_DIR)%.o: $(SRC_DIR)%.c
	@printf "\e[?25l"
#	Create folder
	@mkdir -p $(@D)
#	Compile objects
	@filename=$$(basename $<); filename=$${filename%.*}; \
	BAR=$$(printf "/ — \\ |" | cut -d" " -f$$(($(COUNTER) % 4 + 1))); \
	printf "\r%50s\r\t$(CYAN)Compiling... $(GREEN)$$BAR  $(YELLOW)$$filename$(NC)"; \
	$(eval COUNTER=$(shell echo $$(($(COUNTER)+1))))
	@$(CC) $(FLAGS) $(INC_DIR) -MMD -o $@ -c $<

# ───────────────── #
# ── EXTRA RULES ── #
# ───────────────── #

_show_title:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

#	Check if source exists and needs recompiling
	@if  [ ! -n "$(NAME)" ] || [ ! -n "$(SRCS)" ] || [ ! -d "$(SRC_DIR)" ]; then \
        printf "\t$(CYAN)Source files don't exist$(NC)"; \
		printf "\n\t$(WHITE)────────────────────────$(NC)"; \
		$(MAKE) -s _progress; printf "\n" \
		$(MAKE) -s _show_cursor; \
	elif [ -f "$(NAME)" ] && \
		[ -z "$$(find $(SRC_PATHS) -newer "$(NAME)" 2>/dev/null; find inc -name '*.h' -newer "$(NAME)" 2>/dev/null)" ] && \
		[ $$(find $(OBJS) 2>/dev/null | wc -l) -eq $$(echo "$(OBJS)" | wc -w) ]; then \
        printf "\t$(GREEN)✓ $(YELLOW)$(NAME)$(CYAN) is up to date$(NC)"; \
		printf "\n\t$(WHITE)────────────────────────$(NC)"; \
		$(MAKE) -s _progress; printf "\n" \
		$(MAKE) -s _show_cursor; \
	else \
		printf "\n\t$(WHITE)────────────────────────$(NC)\033[1A\r"; \
		$(MAKE) -s _compile; \
	fi
	@$(MAKE) -s _show_cursor

# ───────────── #
# ── RE-MAKE ── #
# ───────────── #

re:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

#	Check if source exists and needs recompiling
	@if  [ ! -n "$(NAME)" ] || [ ! -n "$(SRCS)" ] || [ ! -d "$(SRC_DIR)" ]; then \
        printf "\t$(CYAN)Source files don't exist$(NC)"; \
		printf "\n\t$(WHITE)────────────────────────$(NC)"; \
		$(MAKE) -s _progress; \
		$(MAKE) -s _show_cursor; \
	fi

#	Delete objects
	@$(MAKE) -s _delete_objects
	@if [ -f $(NAME) ]; then \
		printf "\t$(CYAN)Deleting... $(YELLOW)$(NAME)$(NC)"; \
		rm -f $(NAME); \
	fi
	@printf "\r%50s\r\t$(CYAN)Deleted     $(GREEN)✓ $(YELLOW)$(NAME)$(NC)\n"
	@$(MAKE) -s _progress; printf "\n"
	@-find $(BLD_DIR) -type d -empty -delete >/dev/null 2>&1 || true
	@printf "\t$(WHITE)────────────────────────\n$(NC)"
	@printf "\033[1A\033[1A\r"

#	Compile
	@$(MAKE) -s _compile

# ─────────── #
# ── CLEAN ── #
# ─────────── #

clean:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

	@$(MAKE) -s _delete_objects
	@printf "\r%50s\r\t$(CYAN)Deleted     $(GREEN)✓ $(YELLOW)objects$(NC)\n"

	@$(MAKE) -s _progress; printf "\n"
	@$(MAKE) -s _show_cursor

# ──────────── #
# ── FCLEAN ── #
# ──────────── #

fclean:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

	@$(MAKE) -s _delete_objects
	@if [ -f $(NAME) ]; then \
		printf "\t$(CYAN)Deleting... $(YELLOW)$(NAME)$(NC)"; \
		rm -f $(NAME); \
	fi
	@printf "\r%50s\r\t$(CYAN)Deleted     $(GREEN)✓ $(YELLOW)$(NAME)$(NC)\n"
	@find $(BLD_DIR) -type d -empty -delete >/dev/null 2>&1 || true
	@find  -type d -empty -delete >/dev/null 2>&1 || true
	@rm -rf $(ASAN_BLD_DIR) $(ASAN_NAME) $(FUZZ_BLD_DIR) $(FUZZ_NAME) $(FUZZ_EXPAND_NAME) $(AFL_BLD_DIR) $(AFL_NAME)

	@$(MAKE) -s _progress; printf "\n"
	@$(MAKE) -s _show_cursor

# ────────── #
# ── ASAN ── #
# ────────── #

# Binario aparte con AddressSanitizer y UBSan, porque valgrind no siempre está disponible.
# Usa su propio directorio de objetos para no mezclarse con la compilación normal.

ASAN_NAME			= 42sh-asan
ASAN_BLD_DIR		= build/asan/
ASAN_FLAGS			= -Wall -Wextra -Werror -g -gdwarf-4 -O0 -fsanitize=address,undefined -fno-omit-frame-pointer

asan:
	@$(MAKE) -s NAME=$(ASAN_NAME) BLD_DIR=$(ASAN_BLD_DIR) FLAGS="$(ASAN_FLAGS)"

# ────────── #
# ── FUZZ ── #
# ────────── #

# Fuzzing con libFuzzer, ASan y UBSan: el parser (tests/fuzz/parser.c) y las expansiones
# (tests/fuzz/expand.c), que sustituyen a main.c. Con SH42_FUZZ, las sustituciones de comandos
# y de procesos no ejecutan nada. Se lanzan con tests/fuzz/run.sh

FUZZ_NAME			= 42sh-fuzz
FUZZ_EXPAND_NAME	= 42sh-fuzz-expand
FUZZ_BLD_DIR		= build/fuzz/
FUZZ_FLAGS			= -Wall -Wextra -Werror -g -gdwarf-4 -O2 -DSH42_FUZZ -fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer
FUZZ_OBJS			= $(filter-out $(FUZZ_BLD_DIR)obj/main.o, $(SRCS:%.c=$(FUZZ_BLD_DIR)obj/%.o))

fuzz:
	@$(MAKE) -s BLD_DIR=$(FUZZ_BLD_DIR) FLAGS="$(FUZZ_FLAGS)" $(FUZZ_OBJS)
	@$(CC) $(subst fuzzer-no-link,fuzzer,$(FUZZ_FLAGS)) $(MEMORY_WRAP) $(INC_DIR) tests/fuzz/parser.c $(FUZZ_OBJS) -o $(FUZZ_NAME)
	@$(CC) $(subst fuzzer-no-link,fuzzer,$(FUZZ_FLAGS)) $(MEMORY_WRAP) $(INC_DIR) tests/fuzz/expand.c $(FUZZ_OBJS) -o $(FUZZ_EXPAND_NAME)
	@printf "\r%50s\r\t$(CYAN)Compiled    $(GREEN)✓ $(YELLOW)$(FUZZ_NAME) $(FUZZ_EXPAND_NAME)$(NC)\n"

# Fuzzing del ejecutor con AFL++, ASan y UBSan: el shell entero, con un proceso nuevo por
# entrada. Con SH42_SANDBOX no hay execve, y fork, kill y ulimit están acotados
# (src/internal/sandbox.c). Se lanza con tests/fuzz/run.sh exec

AFL_NAME			= 42sh-afl
AFL_BLD_DIR			= build/afl/
AFL_FLAGS			= -Wall -Wextra -Werror -g -gdwarf-4 -O2 -DSH42_SANDBOX -fsanitize=address,undefined -fno-omit-frame-pointer

afl:
	@AFL_QUIET=1 $(MAKE) -s NAME=$(AFL_NAME) BLD_DIR=$(AFL_BLD_DIR) FLAGS="$(AFL_FLAGS)" CC=afl-clang-fast

# ─────────── #
# ── TESTS ── #
# ─────────── #

test: all
	@tests/parser/run.sh; parser=$$?; tests/shell/run.sh && exit $$parser

test_asan: asan
	@SH42=./$(ASAN_NAME) tests/parser/run.sh; parser=$$?; SH42=./$(ASAN_NAME) tests/shell/run.sh && exit $$parser

# Necesita el entorno virtual: python3 -m venv tests/editor/venv && tests/editor/venv/bin/pip install pyte wcwidth
test_editor: all
	@tests/editor/venv/bin/python tests/editor/run.py

# Control de trabajos y señales en un terminal emulado. Usa el entorno virtual de los tests del editor
test_jobs: all
	@tests/editor/venv/bin/python tests/jobs/run.py

# Las baterías con 42sh bajo valgrind, con las opciones de tests/valgrind/leaks. El editor necesita el entorno virtual
test_valgrind: all
	@tests/valgrind/run.sh

# 42sh bajo valgrind con las opciones más duras y las supresiones de los programas que lanza.
# Los argumentos de 42sh van en ARGS: make leaks ARGS="-c 'ls | wc -l'" (un $$ de make es un $)
leaks: all
	@tests/valgrind/leaks $(ARGS)

# ────────── #
# ── DOCS ── #
# ────────── #

# El manual: comprueba los ejemplos y la cobertura con ./42sh y genera docs/42sh.pdf y la web
# en docs/manual/web. La primera vez crea el entorno virtual con MkDocs y WeasyPrint
DOCS_VENV = docs/manual/venv

$(DOCS_VENV):
	@python3 -m venv $(DOCS_VENV) && $(DOCS_VENV)/bin/pip install -q -r docs/manual/requisitos.txt

docs: all $(DOCS_VENV)
	@$(DOCS_VENV)/bin/python docs/manual/herramientas/construir.py ./$(NAME)

# ───────────────────────────────────────────────────────────── #
# ───────────────────────── FUNCTIONS ───────────────────────── #
# ───────────────────────────────────────────────────────────── #

# ─────────── #
# ── TITLE ── #
# ─────────── #

_title:
# 	@clear;
	@printf "\n$(NC)\t$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★\
	$(INV_CYAN)    $(NC)$(INV_CYAN)$(shell echo $(NAME) | tr a-z A-Z | tr '_' ' ')$(INV_CYAN)    \
	$(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(NC)\n"
	@printf "\t$(WHITE)────────────────────────\n$(NC)"

# ───────────── #
# ── CURSORS ── #
# ───────────── #

_hide_cursor:
	@printf "\e[?25l"
 
_show_cursor:
	@printf "\e[?25h"

# ──────────────────── #
# ── DELETE OBJECTS ── #
# ──────────────────── #

_delete_objects:
	@printf "\n\t$(WHITE)────────────────────────$(NC)\033[1A\r"
	@if [ -n "$(shell find $(OBJ_DIR) -type f -name '*.o' 2>/dev/null)" ]; then \
		COUNTER=0; \
		find $(OBJ_DIR) -type f -name '*.o' | while read -r file; do \
			BAR=$$(printf "/ — \\ |" | cut -d" " -f$$((COUNTER % 4 + 1))); \
			filename=$$(basename $$file); \
			srcpath=$$(find $(SRC_DIR) -type f -name "$${filename%.o}.*" 2>/dev/null); \
			if [ -n "$$srcpath" ]; then \
				rm -f $$file $$(dirname $$file)/$${filename%.o}.d; \
				filename=$${filename%.*}; \
				printf "\r%50s\r\t$(CYAN)Deleting... $(GREEN)$$BAR $(YELLOW)$$filename$(NC)"; sleep 0.05; \
				COUNTER=$$((COUNTER+1)); \
			fi; \
		done; \
	fi; printf "\r%50s\r"
	@-find $(BLD_DIR) -type d -empty -delete >/dev/null 2>&1 || true

wipe:
	@rm -rf $(BLD_DIR)
	@rm -rf $(NAME) $(ASAN_NAME) $(FUZZ_NAME) $(FUZZ_EXPAND_NAME) $(AFL_NAME)

# ─────────────────── #
# ── PROGRESS LINE ── #
# ─────────────────── #

_progress:
	@total=24; printf "\r\t"; for i in $$(seq 1 $$total); do printf "$(RED)─"; sleep 0.01; done; printf "$(NC)"
	@total=24; printf "\r\t"; for i in $$(seq 1 $$total); do printf "─"; sleep 0.01; done; printf "\n$(NC)"

# ─────────── #
# ── PHONY ── #
# ─────────── #

.PHONY: all clean fclean re wipe asan fuzz afl docs leaks test test_asan test_editor test_jobs test_valgrind _show_title _title _hide_cursor _show_cursor _delete_objects _progress
