# NG-nfs-handler -- build incrociata Linux -> Amiga
#
#   make                      -> PLATFORM=os3 (default)
#   make PLATFORM=os3 pktlog  -> build/os3/pktlog-handler
#   make clean
#
#   make PLATFORM=os4 handler -> build/os4/nfs-handler (clib4)
#   make PLATFORM=os4 probe   -> build/os4/clib4probe
#
#   make PLATFORM=mos handler -> build/mos/nfs-handler (MorphOS)
#
# Piattaforme previste: os3 | os4 | mos | aros
# Implementate: os3, os4, mos.

PLATFORM ?= os3
.DEFAULT_GOAL := all
BUILD    := build/$(PLATFORM)

# ---------------------------------------------------------------- os3 ----
ifeq ($(PLATFORM),os3)
# bebbo amiga-gcc: /opt/amiga e' il prefisso standard; altrimenti
# make M68K_PREFIX=/percorso/del/toolchain
M68K_GCC    := $(firstword $(wildcard /opt/amiga/bin/m68k-amigaos-gcc) \
               $(wildcard $(HOME)/toolchains/m68k-amigaos/opt/appveyor/build-agent/opt/amiga/bin/m68k-amigaos-gcc))
M68K_PREFIX ?= $(patsubst %/bin/m68k-amigaos-gcc,%,$(M68K_GCC))
CC          := $(M68K_PREFIX)/bin/m68k-amigaos-gcc
CPUFLAGS    := -m68020
# Handler: niente startup code ne' libc, entry = prima funzione del codice
HANDLER_CFLAGS  := -Os $(CPUFLAGS) -noixemul -Wall -Wextra -Wno-unused-parameter \
                   -fomit-frame-pointer -fno-toplevel-reorder -fno-reorder-functions \
                   -fno-builtin -ffreestanding
HANDLER_LDFLAGS := -noixemul -nostartfiles -nostdlib \
                   -L$(M68K_PREFIX)/m68k-amigaos/lib -L$(M68K_PREFIX)/m68k-amigaos/libnix/lib
HANDLER_LIBS    := -lgcc
# Comandi CLI: startup libnix normale
TOOL_CFLAGS     := -Os $(CPUFLAGS) -noixemul -Wall -Wextra -fomit-frame-pointer
TOOL_LDFLAGS    := -noixemul \
                   -L$(M68K_PREFIX)/m68k-amigaos/lib -L$(M68K_PREFIX)/m68k-amigaos/libnix/lib
# libnfs: compat POSIX nostro (bsdsocket + minilibc)
COMPAT_DIR  := src/net
COMPAT_SRC  := src/net/amiga_compat.c
OPTFLAGS    := -Os $(CPUFLAGS) -noixemul -fomit-frame-pointer
AR          := $(M68K_PREFIX)/bin/m68k-amigaos-ar
endif

ifeq ($(PLATFORM),os4)
# adtools ppc-amigaos-gcc con clib4 (2.x, l'SDK di clib4 in SDK/clib4)
OS4_GCC := $(firstword $(wildcard /opt/ppc-amigaos/bin/ppc-amigaos-gcc) \
           $(wildcard $(HOME)/toolchains/bin/ppc-amigaos-gcc) ppc-amigaos-gcc)
OS4_SDK ?= $(firstword $(wildcard /opt/ppc-amigaos/ppc-amigaos/SDK) \
           $(wildcard $(HOME)/toolchains/ppc-amigaos-rootfs/opt/ppc-amigaos/ppc-amigaos/SDK))
CC      := $(OS4_GCC)
AR      := $(patsubst %-gcc,%-ar,$(OS4_GCC))
STRIP   := $(patsubst %-gcc,%-strip,$(OS4_GCC))
# libnfs: clib4 e' quasi POSIX, il compat sta in src/platform/os4
COMPAT_DIR := src/platform/os4
COMPAT_SRC :=
OPTFLAGS   := -O2 -mcrt=clib4 -D__USE_INLINE__ -Wno-deprecated-declarations
endif
ifeq ($(PLATFORM),mos)
# MorphOS: ppc-morphos-gcc (AmigaPorts + SDK ufficiale). Come OS3: niente
# startup code ne' libc dell'SDK nell'handler, minilibc; entry __start in
# plat_mos.c. make MOS_PREFIX=/percorso se non e' in /opt/ppc-morphos
MOS_PREFIX ?= $(firstword $(wildcard /opt/ppc-morphos) $(wildcard $(HOME)/toolchains/ppc-morphos))
CC          := $(MOS_PREFIX)/bin/ppc-morphos-gcc
AR          := $(MOS_PREFIX)/bin/ppc-morphos-ar
CPUFLAGS    :=
COMPAT_DIR  := src/net
COMPAT_SRC  := src/net/amiga_compat.c
OPTFLAGS    := -O2 -noixemul -fno-toplevel-reorder -DUSE_INLINE_STDARG
endif
ifeq ($(PLATFORM),aros)
$(error PLATFORM=aros non ancora implementato)
endif

# Questo Makefile compila da Linux con i compilatori incrociati; sull'Amiga
# si usa Makefile.amiga.
ifeq ($(filter clean,$(MAKECMDGOALS)),)
ifeq ($(wildcard $(CC)),)
$(error compilatore $(CC) non trovato. Sull'Amiga: make -f Makefile.amiga)
endif
endif

# ---------------------------------------------------------------- target --

# ---------------------------------------------------------------- libnfs --
# libnfs (vendorizzata, sorgenti intatti) compilata con -DAROS e il nostro
# src/net/aros_compat.h in testa al path degli include.
LIBNFS_DIRS := lib mount nfs nfs4 portmap nlm nsm rquota
LIBNFS_SRC  := $(filter-out libnfs/lib/krb5-wrapper.c, \
               $(foreach d,$(LIBNFS_DIRS),$(wildcard libnfs/$(d)/*.c))) \
               $(COMPAT_SRC)
LIBNFS_OBJ  := $(patsubst %.c,$(BUILD)/obj/%.o,$(LIBNFS_SRC))
LIBNFS_INC  := -I$(COMPAT_DIR) -Ilibnfs/include -Ilibnfs/include/nfsc \
               $(foreach d,mount nfs nfs4 portmap nlm nsm rquota,-Ilibnfs/$(d))
LIBNFS_CFLAGS := $(OPTFLAGS) -DAROS -DHAVE_CONFIG_H $(LIBNFS_INC) \
                 -include $(COMPAT_DIR)/config.h

$(BUILD)/obj/%.o: %.c $(COMPAT_DIR)/aros_compat.h $(COMPAT_DIR)/config.h
	@mkdir -p $(dir $@)
	$(CC) $(LIBNFS_CFLAGS) -c $< -o $@

$(BUILD)/libnfs.a: $(LIBNFS_OBJ)
	rm -f $@
	$(AR) rcs $@ $^

ifeq ($(PLATFORM),os3)
all: pktlog nfsdismount nfsls handler notifytest nfsprefs
else
# OS4 e MorphOS: gli strumenti esistono solo per OS3
all: handler
endif

notifytest: $(BUILD)/NotifyTest

$(BUILD)/NotifyTest: tools/notifytest/notifytest.c | $(BUILD)
	$(CC) $(TOOL_CFLAGS) $(TOOL_LDFLAGS) -s -o $@ $<

# ------------------------------------------------------------- nfs-handler --
# Nucleo comune (src/dos/) + strato di piattaforma (src/platform/<os>/).
# OS3: niente startup code ne' libnix: start.s (entry) + handler + libnfs +
# minilibc.
# OS4: plat_os4.o per primo (_start, liste .ctors/.dtors) + clib4 senza crt0
# + crtend.o per ultimo.
PLAT_DIR    := src/platform/$(PLATFORM)
PLAT_INC    := -Isrc/platform -Isrc/libc
ifeq ($(PLATFORM),os4)
HANDLER_OBJ := $(BUILD)/obj/$(PLAT_DIR)/plat_$(PLATFORM).o \
               $(BUILD)/obj/src/dos/nfs-handler.o \
               $(BUILD)/obj/src/dos/tz.o \
               $(BUILD)/obj/src/dos/uaem.o
else ifeq ($(PLATFORM),mos)
# plat_mos.o per primo: __start e' la sua prima funzione
HANDLER_OBJ := $(BUILD)/obj/$(PLAT_DIR)/plat_$(PLATFORM).o \
               $(BUILD)/obj/src/dos/nfs-handler.o \
               $(BUILD)/obj/src/dos/tz.o \
               $(BUILD)/obj/src/dos/uaem.o
else
HANDLER_OBJ := $(BUILD)/obj/$(PLAT_DIR)/start.o \
               $(BUILD)/obj/src/dos/nfs-handler.o \
               $(BUILD)/obj/src/dos/tz.o \
               $(BUILD)/obj/src/dos/uaem.o \
               $(BUILD)/obj/$(PLAT_DIR)/plat_$(PLATFORM).o
endif
HANDLER_DEPS := $(COMPAT_DIR)/aros_compat.h $(COMPAT_DIR)/config.h src/libc/minilibc.h \
                src/platform/platform.h

$(BUILD)/obj/$(PLAT_DIR)/start.o: $(PLAT_DIR)/start.s
	@mkdir -p $(dir $@)
	$(CC) $(CPUFLAGS) -c $< -o $@

# Numeri di build: un file per programma (non nel repo) che cresce di 1
# quando cambia uno dei suoi sorgenti; stesso numero per tutte le
# piattaforme compilate dagli stessi sorgenti. Finisce nella stringa $VER.
#   .buildnum          nfs-handler
#   .buildnum-nfsprefs NFSPrefs
#   .buildnum-nfsls    nfsls
BUILDNUM_INC  = @n=$$(cat $@ 2>/dev/null || echo 0); echo $$((n + 1)) > $@; echo "$(1) build $$((n + 1))"
buildnum_defs = -DBUILD_NUM=$(shell cat $(1)) -DBUILD_DATE='"$(shell date +%d.%m.%Y)"'

BUILDNUM_FILE := .buildnum
HANDLER_SRCS  := src/dos/nfs-handler.c src/dos/tz.c src/dos/tz.h src/dos/uaem.c src/dos/uaem.h \
                 src/platform/platform.h \
                 $(wildcard src/platform/*/*.c src/platform/*/*.s src/libc/minilibc.*)
$(BUILDNUM_FILE): $(HANDLER_SRCS)
	$(call BUILDNUM_INC,nfs-handler)
BUILDNUM_DEFS = $(call buildnum_defs,$(BUILDNUM_FILE))

$(BUILD)/obj/src/dos/nfs-handler.o: src/dos/nfs-handler.c src/dos/tz.h src/dos/uaem.h $(HANDLER_DEPS) $(BUILDNUM_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(LIBNFS_CFLAGS) $(PLAT_INC) $(BUILDNUM_DEFS) -Wall -Wextra -Wno-unused-parameter -c $< -o $@

$(BUILD)/obj/src/dos/tz.o: src/dos/tz.c src/dos/tz.h
	@mkdir -p $(dir $@)
	$(CC) $(LIBNFS_CFLAGS) -Wall -Wextra -c $< -o $@

$(BUILD)/obj/src/dos/uaem.o: src/dos/uaem.c src/dos/uaem.h
	@mkdir -p $(dir $@)
	$(CC) $(LIBNFS_CFLAGS) -Wall -Wextra -c $< -o $@

$(BUILD)/obj/$(PLAT_DIR)/plat_$(PLATFORM).o: $(PLAT_DIR)/plat_$(PLATFORM).c $(HANDLER_DEPS) \
                                            $(wildcard src/platform/os3/plat_os3.c)
	@mkdir -p $(dir $@)
	$(CC) $(LIBNFS_CFLAGS) $(PLAT_INC) -Wall -Wextra -Wno-unused-parameter -c $< -o $@

# minilibc: niente builtin/trasformazioni in memset/memcpy (ricorsione!)
$(BUILD)/obj/src/libc/minilibc.o: src/libc/minilibc.c src/libc/minilibc.h
	@mkdir -p $(dir $@)
	$(CC) -Os $(CPUFLAGS) -noixemul -fomit-frame-pointer -ffreestanding -fno-builtin \
	      -fno-tree-loop-distribute-patterns -Isrc/libc -Wall -c $< -o $@

handler: $(BUILD)/nfs-handler

ifeq ($(PLATFORM),os4)
$(BUILD)/nfs-handler: $(HANDLER_OBJ) $(BUILD)/libnfs.a
	$(CC) -mcrt=clib4 -nostartfiles -o $@ \
	      $(HANDLER_OBJ) $(BUILD)/libnfs.a $(OS4_SDK)/clib4/lib/crtend.o
else ifeq ($(PLATFORM),mos)
$(BUILD)/nfs-handler: $(HANDLER_OBJ) $(BUILD)/obj/src/libc/minilibc.o $(BUILD)/libnfs.a
	$(CC) -noixemul -nostartfiles -nostdlib -o $@ \
	      $(HANDLER_OBJ) $(BUILD)/libnfs.a $(BUILD)/obj/src/libc/minilibc.o -labox -lgcc
else
# start.o DEVE essere il primo oggetto
$(BUILD)/nfs-handler: $(HANDLER_OBJ) $(BUILD)/obj/src/libc/minilibc.o $(BUILD)/libnfs.a
	$(CC) $(CPUFLAGS) -noixemul -nostartfiles -nostdlib -o $@ \
	      $(HANDLER_OBJ) $(BUILD)/libnfs.a $(BUILD)/obj/src/libc/minilibc.o -lgcc
# (minilibc.o anche dopo libnfs.a: risolve i simboli richiesti dalla libreria)
endif

# NFSPrefs: un solo binario 68k anche per OS4, MorphOS e AROS 68k (GadTools)
nfsprefs: $(BUILD)/NFSPrefs $(BUILD)/NFSPrefs.info
# icona in stile Prefs di OS3, generata da tools/nfsprefs_icon.py
$(BUILD)/NFSPrefs.info: src/prefs/NFSPrefs.info | $(BUILD)
	cp $< $@

# l'icona predefinita delle mountlist (src/prefs/mountlist.info) e' nel binario
$(BUILD)/obj/mountlist_icon.h: src/prefs/mountlist.info
	@mkdir -p $(dir $@)
	cd src/prefs && xxd -i mountlist.info > $(CURDIR)/$@

# elenco degli export (tappa 2): exports.c con libnfs, compilato come libnfs
PREFS_SRCS := src/prefs/nfsprefs.c src/prefs/core.c src/prefs/core.h src/prefs/exports.h \
              src/prefs/exports.c src/prefs/about_art.h src/prefs/mui_stubs.c src/prefs/mountlist.info \
              src/dos/tz.c src/dos/tz.h
.buildnum-nfsprefs: $(PREFS_SRCS)
	$(call BUILDNUM_INC,NFSPrefs)

$(BUILD)/NFSPrefs: $(PREFS_SRCS) .buildnum-nfsprefs \
                   $(BUILD)/obj/mountlist_icon.h \
                   $(BUILD)/obj/src/prefs/exports.o $(BUILD)/libnfs.a | $(BUILD)
	$(CC) $(TOOL_CFLAGS) -I$(BUILD)/obj -Isrc/dos $(call buildnum_defs,.buildnum-nfsprefs) \
	      $(TOOL_LDFLAGS) -s -o $@ \
	      src/prefs/nfsprefs.c src/prefs/core.c src/prefs/mui_stubs.c src/dos/tz.c \
	      $(BUILD)/obj/src/prefs/exports.o $(BUILD)/libnfs.a

nfsls: $(BUILD)/nfsls

.buildnum-nfsls: tools/nfsls/nfsls.c
	$(call BUILDNUM_INC,nfsls)

$(BUILD)/nfsls: tools/nfsls/nfsls.c .buildnum-nfsls $(BUILD)/libnfs.a
	$(CC) $(TOOL_CFLAGS) $(LIBNFS_INC) -DAROS -DHAVE_CONFIG_H \
	      $(call buildnum_defs,.buildnum-nfsls) $(TOOL_LDFLAGS) \
	      -o $@ $< $(BUILD)/libnfs.a

# ------------------------------------------------------------ clib4probe --
# OS4: handler di prova con clib4 senza crt0 (vedi tools/clib4probe/).
# crtend.o chiude le liste .ctors/.dtors aperte in clib4probe.c.
probe: $(BUILD)/clib4probe

$(BUILD)/clib4probe: tools/clib4probe/clib4probe.c | $(BUILD)
	$(CC) -mcrt=clib4 -O2 -Wall -Wextra -Wno-unused-parameter -nostartfiles \
	      -o $@ $< $(OS4_SDK)/clib4/lib/crtend.o

# OS4 e MorphOS: prova dei pacchetti a 64 bit (vedi tools/bigtest/)
bigtest: $(BUILD)/bigtest

ifeq ($(PLATFORM),mos)
$(BUILD)/bigtest: tools/bigtest/bigtest-mos.c | $(BUILD)
	$(CC) -O2 -noixemul -Wall -o $@ $<
else
$(BUILD)/bigtest: tools/bigtest/bigtest.c | $(BUILD)
	$(CC) -O2 -Wall -o $@ $<
endif

pktlog: $(BUILD)/pktlog-handler
nfsdismount: $(BUILD)/NFSDismount

$(BUILD):
	mkdir -p $@

# start.s DEVE essere il primo oggetto: e' il punto d'ingresso dell'handler
PKTLOG_SRC := tools/pktlog-handler/start.s tools/pktlog-handler/pktlog-handler.c

$(BUILD)/pktlog-handler: $(PKTLOG_SRC) | $(BUILD)
	$(CC) $(HANDLER_CFLAGS) $(HANDLER_LDFLAGS) -o $@ $(PKTLOG_SRC) $(HANDLER_LIBS)

$(BUILD)/NFSDismount: tools/nfsdismount/nfsdismount.c | $(BUILD)
	$(CC) $(TOOL_CFLAGS) $(TOOL_LDFLAGS) -o $@ $<

# ------------------------------------------------------------------- dist --
# Archivio di rilascio unico OS3 + OS4 + MorphOS: binari (senza simboli), mountlist
# con icona per ciascun sistema, documentazione, licenze e sorgenti completi
# (richiesti dalla LGPL). Ricompila tutte le piattaforme con sub-make.
# In Source/ vanno SOLO i file tracciati da git: le mountlist con i dati
# della rete locale (test/*/local/, escluse da git) non devono uscire.
DIST_TOP  := build/dist
DIST_DIR  := $(DIST_TOP)/NG-nfs-handler
# Toolchain dai prefissi gia' usati per compilare (M68K_PREFIX, OS4_SDK),
# cosi' "make dist M68K_PREFIX=... OS4_SDK=..." vale anche qui.
OS3_STRIP := $(if $(M68K_PREFIX),$(M68K_PREFIX)/bin/m68k-amigaos-strip,m68k-amigaos-strip)
OS4_STRIP := $(firstword $(wildcard /opt/ppc-amigaos/bin/ppc-amigaos-strip) \
             $(wildcard $(HOME)/toolchains/bin/ppc-amigaos-strip) ppc-amigaos-strip)
DIST_OS4_SDK := $(or $(OS4_SDK),$(firstword $(wildcard /opt/ppc-amigaos/ppc-amigaos/SDK) \
                $(wildcard $(HOME)/toolchains/ppc-amigaos-rootfs/opt/ppc-amigaos/ppc-amigaos/SDK)))
CLIB4_LICENSE := $(DIST_OS4_SDK)/clib4/LICENSE
DIST_MOS_PREFIX := $(or $(MOS_PREFIX),$(firstword $(wildcard /opt/ppc-morphos) \
                   $(wildcard $(HOME)/toolchains/ppc-morphos)))
MOS_STRIP := $(DIST_MOS_PREFIX)/bin/ppc-morphos-strip

# distdir: solo la cartella build/dist (per le prove); dist: anche il .lha
distdir:
	@command -v $(OS3_STRIP) >/dev/null || { echo "m68k-amigaos-strip non trovato: make dist M68K_PREFIX=..."; exit 1; }
	@test -f $(CLIB4_LICENSE) || { echo "LICENSE di clib4 non trovata: make dist OS4_SDK=..."; exit 1; }
	@test -x $(MOS_STRIP) || { echo "ppc-morphos-strip non trovato: make dist MOS_PREFIX=..."; exit 1; }
	$(MAKE) PLATFORM=os3 nfsdismount nfsls handler notifytest nfsprefs
	$(MAKE) PLATFORM=os4 handler
	$(MAKE) PLATFORM=mos MOS_PREFIX=$(DIST_MOS_PREFIX) handler
	rm -rf $(DIST_TOP)
	mkdir -p $(DIST_DIR)/OS3/L $(DIST_DIR)/OS3/C $(DIST_DIR)/OS3/Tools \
	         $(DIST_DIR)/OS4/L $(DIST_DIR)/MOS/L $(DIST_DIR)/MOS/C \
	         $(DIST_DIR)/Docs $(DIST_DIR)/Source
	cp build/os3/nfs-handler $(DIST_DIR)/OS3/L/
	@# NFSPrefs: un solo binario 68k per tutti i sistemi, in cima all'archivio
	cp build/os3/NFSPrefs build/os3/NFSPrefs.info $(DIST_DIR)/
	$(OS3_STRIP) $(DIST_DIR)/NFSPrefs
	cp build/os3/NFSDismount $(DIST_DIR)/OS3/C/
	cp build/os3/nfsls build/os3/NotifyTest $(DIST_DIR)/OS3/Tools/
	$(OS3_STRIP) $(DIST_DIR)/OS3/L/nfs-handler $(DIST_DIR)/OS3/C/NFSDismount \
	             $(DIST_DIR)/OS3/Tools/nfsls $(DIST_DIR)/OS3/Tools/NotifyTest
	cp build/os4/nfs-handler $(DIST_DIR)/OS4/L/
	$(OS4_STRIP) $(DIST_DIR)/OS4/L/nfs-handler
	cp build/mos/nfs-handler $(DIST_DIR)/MOS/L/
	@# MorphOS: __abox__ (eseguibile nativo) e __start (ingresso) restano
	$(MOS_STRIP) --strip-unneeded -K __abox__ -K __start -R .comment \
	             $(DIST_DIR)/MOS/L/nfs-handler
	cp $(DIST_DIR)/OS3/C/NFSDismount $(DIST_DIR)/MOS/C/
	cp -r dist/OS3/Storage $(DIST_DIR)/OS3/
	cp -r dist/OS4/Storage $(DIST_DIR)/OS4/
	cp -r dist/MOS/Storage $(DIST_DIR)/MOS/
	cp doc/nfs-handler.txt doc/nfs-handler.it.txt COPYING $(DIST_DIR)/Docs/
	cp libnfs/COPYING $(DIST_DIR)/Docs/COPYING.libnfs
	cp $(CLIB4_LICENSE) $(DIST_DIR)/Docs/COPYING.clib4
	cp dist/NG-nfs-handler.readme $(DIST_DIR)/
	cp dist/Install-NG-nfs-handler dist/Install-NG-nfs-handler.info $(DIST_DIR)/
	python3 tools/txt2guide.py doc/nfs-handler.txt $(DIST_DIR)/Docs/nfs-handler.guide
	python3 tools/txt2guide.py doc/nfs-handler.it.txt $(DIST_DIR)/Docs/nfs-handler.it.guide
	git ls-files -z -- Makefile Makefile.amiga README.md COPYING src tools libnfs test doc dist | \
	    xargs -0 cp --parents -t $(DIST_DIR)/Source/

dist: distdir
	rm -f build/NG-nfs-handler.lha
	@# tutto in un solo cassetto: NG-nfs-handler/ (readme compreso)
	cd $(DIST_TOP) && lha -aq ../NG-nfs-handler.lha NG-nfs-handler
	@echo "Creato build/NG-nfs-handler.lha"

clean:
	rm -rf build

.PHONY: probe bigtest all pktlog nfsdismount nfsls nfsprefs handler notifytest distdir dist clean
