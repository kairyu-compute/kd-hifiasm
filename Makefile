CXX?=		g++
CC?=		gcc

UNAME_M:=	$(shell uname -m)
UNAME_S:=	$(shell uname -s)

ARCH_FLAGS=
ifeq ($(filter x86_64 amd64 i686 i386,$(UNAME_M)),$(UNAME_M))
	ARCH_FLAGS= -msse4.2 -mpopcnt
endif

CXXFLAGS=	-g -O3 $(ARCH_FLAGS) -fomit-frame-pointer -Wall
CFLAGS=		-g -O3 $(ARCH_FLAGS) -fomit-frame-pointer -Wall
CPPFLAGS=
INCLUDES=
LIBS=		-lz -lpthread -lm

# Optional libdeflate acceleration (HAVE_LIBDEFLATE=auto|1|0)
HAVE_LIBDEFLATE?= auto
LIBDEFLATE_PREFIX?=

ifeq ($(HAVE_LIBDEFLATE),auto)
	ifneq ($(LIBDEFLATE_PREFIX),)
		HAVE_LIBDEFLATE:= 1
	else ifneq ($(wildcard /opt/homebrew/opt/libdeflate/include/libdeflate.h),)
		LIBDEFLATE_PREFIX:= /opt/homebrew/opt/libdeflate
		HAVE_LIBDEFLATE:= 1
	else ifneq ($(wildcard /usr/local/opt/libdeflate/include/libdeflate.h),)
		LIBDEFLATE_PREFIX:= /usr/local/opt/libdeflate
		HAVE_LIBDEFLATE:= 1
	else ifeq ($(shell pkg-config --exists libdeflate 2>/dev/null && echo 1),1)
		HAVE_LIBDEFLATE:= 1
	else ifneq ($(wildcard /usr/include/libdeflate.h),)
		HAVE_LIBDEFLATE:= 1
	else
		HAVE_LIBDEFLATE:= 0
	endif
endif

ifeq ($(HAVE_LIBDEFLATE),1)
	CPPFLAGS+= -DHAVE_LIBDEFLATE
	ifneq ($(LIBDEFLATE_PREFIX),)
		INCLUDES+= -I$(LIBDEFLATE_PREFIX)/include
		LIBS:= -L$(LIBDEFLATE_PREFIX)/lib -Wl,-rpath,$(LIBDEFLATE_PREFIX)/lib -ldeflate $(LIBS)
	else ifeq ($(shell pkg-config --exists libdeflate 2>/dev/null && echo 1),1)
		INCLUDES+= $(shell pkg-config --cflags libdeflate)
		LIBS:= $(shell pkg-config --libs libdeflate) $(LIBS)
	else ifneq ($(wildcard /opt/homebrew/opt/libdeflate/include/libdeflate.h),)
		INCLUDES+= -I/opt/homebrew/opt/libdeflate/include
		LIBS:= -L/opt/homebrew/opt/libdeflate/lib -Wl,-rpath,/opt/homebrew/opt/libdeflate/lib -ldeflate $(LIBS)
	else ifneq ($(wildcard /usr/local/opt/libdeflate/include/libdeflate.h),)
		INCLUDES+= -I/usr/local/opt/libdeflate/include
		LIBS:= -L/usr/local/opt/libdeflate/lib -Wl,-rpath,/usr/local/opt/libdeflate/lib -ldeflate $(LIBS)
	else
		LIBS:= -ldeflate $(LIBS)
	endif
endif

OBJS=		CommandLines.o Process_Read.o Assembly.o Hash_Table.o \
			POA.o Correct.o Levenshtein_distance.o Overlaps.o Trio.o kthread.o Purge_Dups.o \
			htab.o hist.o sketch.o anchor.o extract.o sys.o hic.o rcut.o horder.o ecovlp.o \
			tovlp.o inter.o kalloc.o gfa_ut.o gchain_map.o kd_gzio.o kd_budget.o
EXE=		kd-hifiasm

ifneq ($(asan),)
	CXXFLAGS+=-fsanitize=address
	CFLAGS+=-fsanitize=address
	LIBS+=-fsanitize=address
endif

.SUFFIXES:.cpp .c .o
.PHONY:all clean depend

.cpp.o:
		$(CXX) -c $(CXXFLAGS) $(CPPFLAGS) $(INCLUDES) $< -o $@

.c.o:
		$(CC) -c $(CFLAGS) $(CPPFLAGS) $(INCLUDES) $< -o $@

all:$(EXE)

$(EXE):$(OBJS) main.o
		$(CXX) $(CXXFLAGS) $^ -o $@ $(LIBS)

clean:
		rm -fr gmon.out *.o a.out $(EXE) hifiasm *~ *.a *.dSYM

depend:
		(LC_ALL=C; export LC_ALL; makedepend -Y -- $(CPPFLAGS) $(DFLAGS) -- *.cpp)

# DO NOT DELETE

Assembly.o: Assembly.h CommandLines.h Process_Read.h Overlaps.h kvec.h kdq.h
Assembly.o: Hash_Table.h htab.h POA.h Correct.h Levenshtein_distance.h
Assembly.o: kthread.h ecovlp.h
CommandLines.o: CommandLines.h ketopt.h kd_budget.h kd_gzio.h
Correct.o: Correct.h Hash_Table.h htab.h Process_Read.h Overlaps.h kvec.h
Correct.o: kdq.h CommandLines.h Levenshtein_distance.h POA.h Assembly.h
Correct.o: ksort.h kd_simd_neon.h
Hash_Table.o: Hash_Table.h htab.h Process_Read.h Overlaps.h kvec.h kdq.h
Hash_Table.o: CommandLines.h ksort.h
Levenshtein_distance.o: Levenshtein_distance.h kd_simd_neon.h
Output.o: Output.h CommandLines.h
Overlaps.o: Overlaps.h kvec.h kdq.h ksort.h Process_Read.h CommandLines.h
Overlaps.o: Hash_Table.h htab.h Correct.h Levenshtein_distance.h POA.h
Overlaps.o: Purge_Dups.h
POA.o: POA.h Hash_Table.h htab.h Process_Read.h Overlaps.h kvec.h kdq.h
POA.o: CommandLines.h Correct.h Levenshtein_distance.h
Process_Read.o: Process_Read.h Overlaps.h kvec.h kdq.h CommandLines.h
Purge_Dups.o: ksort.h Purge_Dups.h kvec.h kdq.h Overlaps.h Hash_Table.h
Purge_Dups.o: htab.h Process_Read.h CommandLines.h Correct.h
Purge_Dups.o: Levenshtein_distance.h POA.h kthread.h
ecovlp.o: Hash_Table.h Process_Read.h Overlaps.h kthread.h
Trio.o: khashl.h kthread.h kseq.h Process_Read.h Overlaps.h kvec.h kdq.h
Trio.o: CommandLines.h htab.h
anchor.o: htab.h Process_Read.h Overlaps.h kvec.h kdq.h CommandLines.h
anchor.o: ksort.h Hash_Table.h
extract.o: Process_Read.h Overlaps.h kvec.h kdq.h CommandLines.h khashl.h
extract.o: kseq.h
hist.o: htab.h Process_Read.h Overlaps.h kvec.h kdq.h CommandLines.h
htab.o: kthread.h khashl.h kseq.h ksort.h htab.h Process_Read.h Overlaps.h
htab.o: kvec.h kdq.h CommandLines.h kd_gzio.h
kthread.o: kthread.h
main.o: CommandLines.h Process_Read.h Overlaps.h kvec.h kdq.h Assembly.h
main.o: Levenshtein_distance.h htab.h
sketch.o: kvec.h htab.h Process_Read.h Overlaps.h kdq.h CommandLines.h
sys.o: htab.h Process_Read.h Overlaps.h kvec.h kdq.h CommandLines.h
hic.o: hic.h kd_gzio.h
rcut.o: rcut.h
horder.o: horder.h
tovlp.o: tovlp.h
inter.o: inter.h Process_Read.h kd_gzio.h
kalloc.o: kalloc.h
gfa_ut.o: Overlaps.h
gchain_map.o: gchain_map.h
kd_gzio.o: kd_gzio.h
kd_budget.o: kd_budget.h kd_gzio.h kd_simd_neon.h
