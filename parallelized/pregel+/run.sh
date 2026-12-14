#!/bin/sh

if [ -z "$1" ]; then
       echo "Error: \$1 should be # comp_nodes."
       exit 1
fi

echo "$1"

mpdallexit
CSSmpdboot

rm -f part-00000
hdfs dfs -mkdir /user/kgavri/input
hdfs dfs -copyFromLocal ./input/*.txt /user/kgavri/input

echo "Start time = "
date +%s.%N

mpiexec -n $1 ./run

echo "End time = "
date +%s.%N

rm -f ./output/*
hdfs dfs -copyToLocal /user/kgavri/output/ .
cat ./output/*

mpdallexit
