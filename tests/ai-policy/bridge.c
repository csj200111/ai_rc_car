#include <string.h>
#include "AiPolicy.h"
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif
API int predict(const float *obs,float *logits,unsigned int *action) {
    AiWorkspace w;
    memcpy(w.observation,obs,sizeof(w.observation));
    int ok=AI_Predict(&w,action);
    if(ok) memcpy(logits,w.logits,sizeof(w.logits));
    return ok;
}
API void encode(const unsigned int *values,const unsigned int *valid,const unsigned int *states,
                unsigned int applied,float *out) {
    AvoidanceInput in={{0},{0},{0},{0}};
    for(unsigned int i=0;i<3;++i) {in.value[i]=values[i];in.valid[i]=valid[i];in.state[i]=states[i];}
    AI_Observation(&in,applied,out);
}
API unsigned int workspace_bytes(void) {return sizeof(AiWorkspace);}
API unsigned int weight_bytes(void) {return AI_WEIGHT_BYTES;}
API unsigned int batch(const float *obs,unsigned int count,unsigned int repeats) {
    AiWorkspace w;unsigned int action=0,sum=0;
    for(unsigned int r=0;r<repeats;++r) for(unsigned int n=0;n<count;++n) {
        memcpy(w.observation,obs+19*n,sizeof(w.observation));
        if(AI_Predict(&w,&action)) sum+=action;
    }
    return sum;
}
