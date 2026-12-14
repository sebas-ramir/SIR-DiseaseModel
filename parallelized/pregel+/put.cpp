// Uploads a local graph file to an HDFS folder with Pregel+'s own putf() (system/utils/ydhdfs2.h).
// putf() deletes and recreates the folder, then writes the file as part_0, part_1, ...,
// starting a new part whenever the current one would pass 8 MB (HDFS_BLOCK_SIZE).
// Pregel+ hands whole files to workers, so these parts are what the workers share when loading.
//
// Build: make put
// Run:   ./put LOCAL_FILE HDFS_FOLDER

#include "utils/ydhdfs.h"

int main(int argc, char* argv[]) {
    if (argc != 3) {
        cerr << "usage: put LOCAL_FILE HDFS_FOLDER" << endl;
        return 1;
    }
    putf(argv[1], argv[2]);  // exits with an error message if anything fails
    return 0;
}
