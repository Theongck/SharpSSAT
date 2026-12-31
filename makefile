RM := rm -rf
SUBDIRS := \
src \

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS := \
./src/strategy.cpp \
./src/basic_types.cpp \
./src/component_management.cpp \
./src/cache/keys/packed_ids.cpp \
./src/instance.cpp \
./src/main.cpp \
./src/solver.cpp 

OBJS := \
strategy.o \
basic_types.o \
component_management.o \
packed_ids.o \
instance.o \
main.o \
solver.o 

CPP_DEPS := \
strategy.d \
basic_types.d \
component_management.d \
packed_ids.d \
instance.d \
main.d \
solver.d 

vpath %.cpp src src/cache/keys

%.o: %.cpp
	@echo 'Building file: $<'
	@echo 'Invoking: GCC C++ Compiler'
	g++ -O3 -std=c++20 -c -fmessage-length=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$(@:%.o=%.d)" -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '

LIBS := -lgmpxx -lgmp

# All Target
all: SharpSSAT

# Tool invocations
SharpSSAT: $(OBJS) 
	@echo 'Building target: $@'
	@echo 'Invoking: GCC C++ Linker'
	g++ -L/usr/lib/ -o "SharpSSAT" $(OBJS) $(LIBS)
	@echo 'Finished building target: $@'
	@echo ' '

# Other Targets
clean:
	-$(RM) $(OBJS)$(CPP_DEPS) SharpSSAT tests/cache/test_cache.out
	-@echo ' '

.PHONY: all clean dependents

ifneq ($(MAKECMDGOALS),clean)
ifneq ($(strip $(CPP_DEPS)),)
-include $(CPP_DEPS)
endif
endif

.PHONY: test
test: SharpSSAT
	g++ -std=c++20 -O2 -Isrc tests/cache/test_cache.cpp $(filter-out main.o,$(OBJS)) $(LIBS) -o tests/cache/test_cache.out
	./tests/cache/test_cache.out >&2
	python3 tests/cache/test_solver.py -v
	python3 -B benchmarks/test_bench.py -v
