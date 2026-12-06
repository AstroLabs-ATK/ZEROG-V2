CXX ?= g++
CXXFLAGS_COMMON = -std=c++17 -Wall -Wextra -Iinclude -Itests
SRC = tests/run_all.cpp tests/test_features.cpp tests/test_world.cpp tests/test_orbit.cpp tests/test_input.cpp tests/test_dsp.cpp tests/test_texture.cpp tests/test_charrack.cpp tests/test_tubeaa.cpp tests/test_engine.cpp tests/test_fxchain.cpp tests/test_portmux.cpp tests/test_fxapp.cpp tests/test_hud.cpp tests/test_hudapp.cpp tests/test_space.cpp tests/test_universe.cpp tests/test_artcache.cpp tests/test_wav.cpp tests/test_resample.cpp tests/test_playq.cpp tests/test_analyzer.cpp tests/test_xmb.cpp tests/test_pluginstatus.cpp tests/test_vis.cpp tests/test_tinyheap.cpp tests/test_perfprofile.cpp tests/test_taicfg.cpp tests/test_speedstat.cpp tests/test_tidy.cpp tests/test_fastscroll.cpp tests/test_cover.cpp tests/test_pluginlist.cpp tests/test_devtest.cpp tests/test_audiochk.cpp tests/test_texgen.cpp tests/test_frameadvice.cpp tests/test_calib.cpp tests/test_summer_io.cpp tests/test_summer_loud.cpp tests/test_summer_third.cpp tests/test_summer_circuit.cpp tests/test_summer_eq.cpp tests/test_summer_voicing.cpp tests/test_summer_stage.cpp tests/test_summer_chain.cpp tests/test_summer_render.cpp tests/test_summer_io2.cpp tests/test_summer_rt.cpp tests/test_usbtee.cpp tests/test_taiconfig.cpp tests/test_setuplogic.cpp tests/test_report.cpp tests/test_usbbridge.cpp

all: out/zerog_tests

out/zerog_tests: $(SRC) $(wildcard include/zerog/*.h) $(wildcard tests/*.h)
	@mkdir -p out
	$(CXX) $(CXXFLAGS_COMMON) -O2 -DNDEBUG $(SRC) -pthread -o $@

out/zerog_tests_san: $(SRC) $(wildcard include/zerog/*.h) $(wildcard tests/*.h)
	@mkdir -p out
	$(CXX) $(CXXFLAGS_COMMON) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $(SRC) -pthread -o $@

out/bench: tests/bench.cpp $(wildcard include/zerog/*.h)
	@mkdir -p out
	$(CXX) $(CXXFLAGS_COMMON) -O2 -DNDEBUG tests/bench.cpp -o $@

test: out/zerog_tests
	./out/zerog_tests out/results.csv

test-san: out/zerog_tests_san
	./out/zerog_tests_san out/results_san.csv

bench: out/bench
	./out/bench

.PHONY: all test test-san bench

out/bench_texture: tests/bench_texture.cpp include/zerog/texture.h
	@mkdir -p out
	$(CXX) $(CXXFLAGS_COMMON) -O2 -DNDEBUG tests/bench_texture.cpp -o $@

bench-texture: out/bench_texture
	./out/bench_texture

.PHONY: bench-texture
