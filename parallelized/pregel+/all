#!/bin/sh

if [ -z "$1" ]; then
       echo "Error: \$1: workers"
       exit 1
fi

if [ -z "$2" ]; then
       echo "Error: \$2: #comp_nodes"
       exit 1
fi

echo "$1"
echo "$2"

$HADOOP_HOME/rm-hadoop-tmp-files.sh $HADOOP_HOME/etc/hadoop/$1
$HADOOP_HOME/reformat.sh
./run.sh $2
stop-all.sh
