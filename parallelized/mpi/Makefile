MPICXX ?= mpic++
CXXFLAGS ?= -O2

all: sir_mpi

sir_mpi: sir_mpi.cpp ../../sequential/*.h ../../sequential/graph_input.cpp
	$(MPICXX) $(CXXFLAGS) -std=c++17 -ffp-contract=off sir_mpi.cpp -o sir_mpi $(LDLIBS)

clean:
	rm -f sir_mpi
