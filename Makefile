# SPDX-License-Identifier: GPL-3.0-or-later
# La copie de développement complète conserve ses cibles Java dans un fichier séparé.
ifneq ($(wildcard Makefile.java),)
include Makefile.java
else
.PHONY: all test lancer
all: qt
test: test-qt
lancer: qt
	./offroad-qt
endif

JOBS ?= 4
.PHONY: qt test-qt paquet-qt
qt:
	cmake -S qt -B qt/build -DCMAKE_BUILD_TYPE=Release
	cmake --build qt/build --parallel $(JOBS) --target offroad-qt

test-qt:
	cmake -S qt -B qt/build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
	cmake --build qt/build --parallel $(JOBS) --target offroad-tests offroad-testedit offroad-testworkshop offroad-testbackgrounds offroad-testcircuits offroad-testworld offroad-testtopo offroad-testtexture
	ctest --test-dir qt/build --output-on-failure

paquet-qt: qt
	./qt/paquet
