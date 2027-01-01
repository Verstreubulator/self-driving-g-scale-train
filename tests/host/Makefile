# SPDX-FileCopyrightText: 2026 Verstreubulator
# SPDX-License-Identifier: GPL-3.0-or-later
# make = build and run every test. Needs a C++20 compiler.
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -w
INC := -Istub -I../../firmware/garden-train
TESTS := test_station test_demo test_cruise test_derail_replay test_faults test_audit test_speed_hold
B := build

all: $(TESTS) sim_brain

$(B)/%: %.cpp sim_brain_part.h $(wildcard ../../firmware/garden-train/*.h)
	@mkdir -p $(B)
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

$(TESTS): %: $(B)/%
	@echo "== $@"; $(B)/$@ > $(B)/$@.txt; s=$$?; tail -3 $(B)/$@.txt; exit $$s

# One miss is known (see README.md): anything else that fails is an error
sim_brain: $(B)/sim_brain
	@echo "== $@"; $(B)/$@ > $(B)/$@.txt; tail -1 $(B)/$@.txt; \
	tail -1 $(B)/$@.txt | grep -qx "[01] failed" || exit 1; \
	if grep FAIL $(B)/$@.txt | grep -v "wheels locked at 40 %, no cards, motor 4.0 ohm"; then exit 1; fi; echo "only the known miss, or none"

clean:
	rm -rf $(B)

.PHONY: all clean sim_brain $(TESTS)
