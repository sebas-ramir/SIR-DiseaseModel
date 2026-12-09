CXXFLAGS ?= -O2
PROGRAMS := mapper reducer prepare_graph
SHARED := records.h $(wildcard ../../sequential/*.h) ../../sequential/graph_input.cpp

.PHONY: all clean
all: $(PROGRAMS)

$(PROGRAMS): %: %.cpp $(SHARED)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -ffp-contract=off $< -o $@ $(LDFLAGS) $(LDLIBS)

clean:
	$(RM) $(PROGRAMS)
