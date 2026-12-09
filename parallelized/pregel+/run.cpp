#include "pregel_app_pagerank.h"

int main(int argc, char* argv[]){
	init_workers();
	pregel_pagerank("/user/css534/input", "/user/css534/output", true);
	worker_finalize();
	return 0;
}
