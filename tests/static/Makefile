# Static checks of our own C code: `make -C tests/static` runs all, or pick one.
# misra needs a finished `make build` in pong-062/.
ROOT := $(abspath ../..)
SOURCES := $(filter-out %/FreeRTOSConfig.h,$(wildcard $(addprefix $(ROOT)/,game/*.[ch] pong-062/source/*.[ch] tests/unit/*.[ch] tests/board/*.[ch])))
DOXYGEN ?= doxygen

.PHONY: all format reformat doxygen misra
all: format doxygen misra
format:
	clang-format --dry-run -Werror $(SOURCES)
reformat:
	clang-format -i $(SOURCES)
doxygen:
	cd $(ROOT)/docs && $(DOXYGEN) Doxyfile
misra:
	python3 misra.py -v
