#include "basic/pregel-dev.h"
#include "../../sequential/seeded_draw.h"
#include "../../sequential/graph_model.h" // GraphParameters, effectiveBeta, InfectionTable
#include <float.h>
using namespace std;

//input line format: vertexID neighbor1 neighbor2 neighbor3 ... neighborN

GraphParameters P;                // set in pregel_sir() before worker.run()
SeededDraw* DRAW = nullptr;                 
InfectionTable TABLE;             // one table per worker is okay because it's deterministic 

// Edge class- only use for weighted graphs 
// struct SIREdge_pregel
// {
// 	double len;
// 	int nb;
// };

// ibinstream & operator<<(ibinstream & m, const SIREdge_pregel & v){
// 	m<<v.len;
// 	m<<v.nb;
// 	return m;
// }

// obinstream & operator>>(obinstream & m, SIREdge_pregel & v){
// 	m>>v.len;
// 	m>>v.nb;
// 	return m;
// }

//====================================

struct SIRValue_pregel{ 
    int id; 
    char state; 
    int infStep; 
    int recStep; // step upon which recovered- used to aggregate num recovered each superstep 
    vector<VertexID> edges; 
};

ibinstream & operator<<(ibinstream & m, const SIRValue_pregel & v){
	m<<v.state;
	m<<v.infStep;
    m<<v.recStep; 
	m<<v.edges;
	return m;
}

obinstream & operator>>(obinstream & m, SIRValue_pregel & v){
	m>>v.state;
	m>>v.infStep;
    m>>v.recStep; 
	m>>v.edges;
	return m;
}

//====================================

struct SIRMsg_pregel
{
	int i; // count infection
};

ibinstream & operator<<(ibinstream & m, const SIRMsg_pregel & v){
	m<<v.i;
	return m;
}

obinstream & operator>>(obinstream & m, SIRMsg_pregel & v){
	m>>v.i;
	return m;
}

//====================================

struct SIRPartial { 
    long long I;
    long long newRec; 
}; // sent from each worker each superstep

struct SIRTotals { 
    long long S;
    long long I;
    long long R; 
}; // computed on the master, sent to all workers

class SIRVertex_pregel : public Vertex<VertexID, SIRValue_pregel, int> {   
public:
    void broadcast() {
        for (size_t i = 0; i < value().edges.size(); i++) {
            send_message(value().edges[i], 1); // if infected, broadcast 1 to all neighbors 
        }
    }

    virtual void compute(MessageContainer& msgs) {
        SIRValue_pregel& v = value();
        if (step_num() == 1) { // day -1: populate initial graph state
            v.state = DRAW->randomUnit(id, initialGraphDay) < P.prev ? 'I' : 'S';
            if (v.state == 'I') {
                v.infStep = 1; 
                broadcast(); 
            } else vote_to_halt();
            return;
        }
        int64_t day = step_num() - 2; // simulation starts at -1, Pregel+ starts count from 1. 
        SIRTotals* g = (SIRTotals*)getAgg(); // totals from the previous day
        TABLE.setBeta(effectiveBeta(P.beta, P.K, g->I, get_vnum())); 
        double u = DRAW->randomUnit(id, day);

        if (v.state == 'S') {
            uint64_t k = 0;
            for (MessageIter it = msgs.begin(); it != msgs.end(); ++it) { // sum up my infected neighbors 
                k += *it;
            }                                                       
            if (u < TABLE.probability(k)) { // calculate odds of becoming infected this superstep 
                v.state = 'I';  
                v.infStep = step_num();  
                broadcast();  // message my neighbors upon infection             
                return; 
            }
            vote_to_halt(); // if I am susceptible but did not become infected, vote to halt. 
        } else if (v.state == 'I') {
            if(u < P.gamma) { // calculate odds of recovering this superstep 
                v.state = 'R'; 
                v.recStep = step_num(); 
                vote_to_halt();
                return; 
            }
            broadcast(); // if I did not recover, message my neighbors that I am infected. 
        } else vote_to_halt();            
    }
};

//====================================

// serialize long long for aggregator- see below 
ibinstream& operator<<(ibinstream& m, long long i) {
    m.raw_bytes(&i, sizeof(long long));
    return m;
}

obinstream& operator>>(obinstream& m, long long& i) {
    i = *(long long*)m.raw_bytes(sizeof(long long));
    return m;
}

ibinstream& operator<<(ibinstream& m, const SIRPartial& p) {
    m<<p.I;
    m<<p.newRec; 
    return m; 
}

obinstream& operator>>(obinstream& m, SIRPartial& p) {
    m>>p.I;
    m>>p.newRec; 
    return m; 
}

ibinstream& operator<<(ibinstream& m, const SIRTotals& t) { 
    m<<t.S;
    m<<t.I;
    m<<t.R;
    return m; 
}

obinstream& operator>>(obinstream& m, SIRTotals& t) { 
    m>>t.S;
    m>>t.I;
    m>>t.R; 
    return m; 
}

class SIRAgg_pregel:public Aggregator<SIRVertex_pregel, SIRPartial, SIRTotals>
{
	private:
		SIRPartial part;                    
        SIRTotals  totals = {0, 0, 0};      
	public:
		virtual void init(){
			part.I = 0;
            part.newRec = 0;  
		}

		virtual void stepPartial(SIRVertex_pregel* v)
		{
			if(v->value().state == 'I') part.I++;
            if (v->value().recStep == step_num()) part.newRec++;   // recovered this superstep   
		}

		virtual void stepFinal(SIRPartial* p)
		{
			part.I += p->I;
            part.newRec += p->newRec;
		}

		virtual SIRPartial* finishPartial(){ return &part; }
		virtual SIRTotals* finishFinal(){ 
            totals.I  = part.I; // part.I always counts total infected
            totals.R += part.newRec; // increment total infected. state cannot change from R, so never decreases. 
            totals.S  = get_vnum() - totals.I - totals.R; // S is all other vertices 
            cout << "day " << step_num() - 2 << "," << totals.S << ","
                 << totals.I << "," << totals.R << endl;

            if (step_num() - 2 >= P.maxIter - 1) forceTerminate();
            return &totals; }
};

class SIRWorker_pregel:public Worker<SIRVertex_pregel, SIRAgg_pregel>
{
	char buf[100];
	public:

		virtual SIRVertex_pregel* toVertex(char* line) {
            SIRVertex_pregel* v = new SIRVertex_pregel;
            char* pch = strtok(line, " \t");
            v->id = atoi(pch);
            v->value().state = 'S'; v->value().infStep = -1; v->value().recStep = -1;
            while ((pch = strtok(NULL, " \t")) != NULL)
                v->value().edges.push_back(atoi(pch));
            return v;
        }

		virtual void toline(SIRVertex_pregel* v, BufferedWriter & writer) {
            sprintf(buf, "%d\t%c %d %d\n", v->id, v->value().state, v->value().infStep, v->value().recStep);
            writer.write(buf);
        }
};

class SIRCombiner_pregel:public Combiner<int>
{
	public:
		virtual void combine(int & old, const int & new_msg)
		{
			old+=new_msg;
		}
};

void pregel_sir(string in_path, string out_path, bool use_combiner, const GraphParameters& params){
    // set global params
    P = params;                       
	validateGraphParameters(P);
	SeededDraw draw(P.seed);
	DRAW = &draw;

	WorkerParams param;
	param.input_path=in_path;
	param.output_path=out_path;
	param.force_write=true;
	param.native_dispatcher=false;

	SIRWorker_pregel worker;
	SIRCombiner_pregel combiner;
	if(use_combiner) worker.setCombiner(&combiner);
	SIRAgg_pregel agg;
	worker.setAggregator(&agg);
	worker.run(param);
}