#!/bin/sh

export MASS_DIR=../..

# Clear JIT lambda cache to ensure fresh compilation
rm -rf .mass_jit_cache

g++ -std=c++20 -Wall SIRVertex.cpp -I$MASS_DIR/source -shared -fPIC -o SIRVertex
g++ -std=c++20 -Wall sir_main.cpp -I$MASS_DIR/source -L$MASS_DIR/ubuntu -lmass -I$MASS_DIR/ubuntu/ssh2/include -L$MASS_DIR/ubuntu/ssh2/lib -lssh2 -o sir