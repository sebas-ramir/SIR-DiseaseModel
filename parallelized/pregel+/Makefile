CCOMPILE=mpic++
# Pregel+ install; override with: make PREGEL_HOME=/path/to/system
PREGEL_HOME ?= $(HOME)/pregel+/system
# $(PREGEL_HOME)/basic lets the "../utils/..." includes in basic/ find the installed utils/
CPPFLAGS= -std=c++17 -I$(HADOOP_HOME)/include -I$(JAVA_HOME)/include -I$(JAVA_HOME)/include/linux -I$(JAVA_HOME)/lib/server -I$(PREGEL_HOME) -I$(PREGEL_HOME)/basic -Wno-deprecated -O2 -ffp-contract=off
LIB = -L$(HADOOP_HOME)/lib/native
LDFLAGS = -lhdfs
SEQUENTIAL = ../../sequential

all: run

run: run.cpp pregel_app_sir.h $(SEQUENTIAL)/graph_model.h $(SEQUENTIAL)/seeded_draw.h
	$(CCOMPILE) run.cpp $(CPPFLAGS) $(LIB) $(LDFLAGS) -o run

clean:
	-rm -f run
