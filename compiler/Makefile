# The Hack C compiler made from PCC: hack-cpp (preprocessor) and hack-ccom.
CC = gcc
CFLAGS = -O2 -g -std=gnu99 -ffp-contract=off -Wall -Wno-unused -Wno-parentheses
O = build
CCOM = pcc/cc/ccom
CPP = pcc/cc/cpp
INC = -DGCC_COMPAT -D_GNU_SOURCE -D_ISOC99_SOURCE -Ihack -I$(CCOM) -I$(CPP) -Ipcc/mip -Ipcc/common -I$(O)

FRONT = builtins compat complex gcc_compat init inline main optim params \
	pftn symtabs trees common unicode softfloat cgram scan
BACK = hostfloat target debug gen opt alloc where emit
vpath %.c $(CCOM) $(CPP) pcc/mip pcc/common hack $(O)

all: hack-cpp hack-ccom

hack-ccom: $(FRONT:%=$(O)/%.o) $(BACK:%=$(O)/%.o)
	$(CC) $(CFLAGS) -o $@ $^
hack-cpp: $(O)/cpp.o $(O)/token.o $(O)/cpc.o $(O)/tempfile.o $(O)/bltin.o $(O)/compat.o
	$(CC) $(CFLAGS) -o $@ $^

HEADERS = $(wildcard hack/*.h $(CCOM)/*.h pcc/*/*.h) $(O)/cgram.c
$(O)/%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<
# The generated ones: make 3.81, which macOS has, does not find them with vpath before
# they exist, and would use its own rule.
$(O)/cgram.o $(O)/scan.o $(O)/bltin.o: $(O)/%.o: $(O)/%.c $(HEADERS)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<
$(O)/cgram.c: $(CCOM)/cgram.y
	@mkdir -p $(O)
	bison -y -Wno-yacc -Wno-conflicts-sr -Wno-other -d -o $@ $<
$(O)/scan.c: $(CCOM)/scan.l
	@mkdir -p $(O)
	flex -o $@ $<

# The names that __has_builtin and __has_attribute know.
$(O)/bltin.c: $(O)/cgram.c $(CCOM)/builtins.c $(CCOM)/gcc_compat.c $(CPP)/mkbltin.awk
	$(CC) $(INC) -E $(CCOM)/builtins.c $(CCOM)/gcc_compat.c | \
		awk -f $(CPP)/mkbltin.awk > $@

clean:
	rm -rf $(O) hack-cpp hack-ccom

.PHONY: all clean
