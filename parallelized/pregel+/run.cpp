#include "pregel_app_sir.h"

int main(int argc, char* argv[]){
	init_workers();
	GraphParameters params;                       // starts with the defaults
	if (argc > 1) params.beta    = atof(argv[1]);
	if (argc > 2) params.K       = atof(argv[2]);
	if (argc > 3) params.gamma   = atof(argv[3]);
	if (argc > 4) params.prev    = atof(argv[4]);
	if (argc > 5) params.seed    = strtoull(argv[5], NULL, 10);
	if (argc > 6) params.maxIter = atoll(argv[6]);
	pregel_sir("/user/kgavri/input", "/user/kgavri/output", true, params);
	worker_finalize();
	return 0;
}
