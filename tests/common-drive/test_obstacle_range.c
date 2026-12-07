#include <assert.h>
#include <stdio.h>
#include "ObstacleMonitor.h"

static void confirm_far(ObstacleState *s, unsigned int channel, unsigned int value) {
    OM_Unknown(s,OM_SENSOR);
    OM_Step(s,&obstacleConfig[channel],1,value,value,100);
    assert(s->state==OM_UNKNOWN && s->reason==OM_CONFIRM);
    OM_Step(s,&obstacleConfig[channel],1,value,value,100);
    assert(s->farCount==1); /* Duplicate never confirms empty space. */
    OM_Step(s,&obstacleConfig[channel],1,value,value,101);
    assert(s->state==OM_UNKNOWN);
    OM_Step(s,&obstacleConfig[channel],1,value,value,102);
    assert(s->state==OM_FAR && s->reason==OM_OK);
}
int main(void) {
    ObstacleState s;
    const ObstacleConfig *right=&obstacleConfig[2];
    const unsigned farValues[]={200,201,251,252,253,397,398,423,499,800};
    for(unsigned i=0;i<sizeof(farValues)/sizeof(farValues[0]);++i)
        confirm_far(&s,2,farValues[i]);
    /* User's US/IL/IR snapshot, all valid and fresh. */
    confirm_far(&s,0,701);confirm_far(&s,1,550);confirm_far(&s,2,252);
    OM_Step(&s,right,1,199,199,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    confirm_far(&s,2,252);OM_Step(&s,right,1,850,850,103);
    assert(s.state==OM_NEAR && s.reason==OM_OK);
    OM_Step(&s,right,1,1005,1005,104);assert(s.state==OM_NEAR);
    OM_Step(&s,right,1,1006,1006,105);assert(s.state==OM_NEAR && s.reason==OM_OK);
    confirm_far(&s,2,252);OM_Step(&s,right,1,0,252,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    confirm_far(&s,2,252);OM_Step(&s,right,1,4095,252,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    confirm_far(&s,2,252);OM_Step(&s,right,0,252,252,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_SENSOR);
    confirm_far(&s,2,252);OM_Step(&s,right,1,252,252,101);
    assert(s.state==OM_UNKNOWN && s.reason==OM_SEQUENCE);
    const ObstacleConfig *left=&obstacleConfig[1];
    const unsigned leftFar[]={200,201,250,251,338,339,550,700};
    for(unsigned i=0;i<sizeof(leftFar)/sizeof(leftFar[0]);++i)
        confirm_far(&s,1,leftFar[i]);
    const unsigned leftBad[]={0,155,199,4095,4096};
    for(unsigned i=0;i<sizeof(leftBad)/sizeof(leftBad[0]);++i) {
        confirm_far(&s,1,250);OM_Step(&s,left,1,leftBad[i],leftBad[i],103);
        assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    }
    confirm_far(&s,1,250);OM_Step(&s,left,1,750,750,103);
    assert(s.state==OM_NEAR && s.reason==OM_OK);
    OM_Step(&s,left,1,200,200,104);assert(s.state==OM_NEAR);
    OM_Step(&s,left,1,200,200,104);assert(s.farCount==1);
    OM_Step(&s,left,1,200,200,105);assert(s.state==OM_NEAR);
    OM_Step(&s,left,1,200,200,106);assert(s.state==OM_FAR && s.reason==OM_OK);
    confirm_far(&s,1,250);OM_Step(&s,left,1,0,250,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    confirm_far(&s,1,250);OM_Step(&s,left,1,4095,250,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    confirm_far(&s,1,250);OM_Step(&s,left,0,250,250,103);
    assert(s.state==OM_UNKNOWN && s.reason==OM_SENSOR);
    confirm_far(&s,1,250);OM_Step(&s,left,1,250,250,101);
    assert(s.state==OM_UNKNOWN && s.reason==OM_SEQUENCE);
    /* Initial band readings must classify conservatively, without inventing FAR. */
    const unsigned bandValue[]={275,747,825};
    for(unsigned ch=0;ch<3;++ch) {
        const ObstacleConfig *c=&obstacleConfig[ch];
        OM_Unknown(&s,OM_SENSOR);
        OM_Step(&s,c,1,bandValue[ch],bandValue[ch],100);
        assert(s.state==OM_NEAR && s.reason==OM_OK);
        OM_Step(&s,c,1,bandValue[ch],bandValue[ch],101);
        assert(s.state==OM_NEAR && s.reason==OM_OK);
        OM_Step(&s,c,1,c->farAt,c->farAt,102);assert(s.state==OM_NEAR && s.farCount==1);
        OM_Step(&s,c,1,c->farAt,c->farAt,102);assert(s.farCount==1);
        OM_Step(&s,c,1,c->farAt,c->farAt,103);assert(s.state==OM_NEAR);
        OM_Step(&s,c,1,c->farAt,c->farAt,104);assert(s.state==OM_FAR && s.reason==OM_OK);
        OM_Step(&s,c,1,bandValue[ch],bandValue[ch],105);assert(s.state==OM_FAR);
        OM_Step(&s,c,0,bandValue[ch],bandValue[ch],106);assert(s.state==OM_UNKNOWN);
        OM_Step(&s,c,1,bandValue[ch],bandValue[ch],107);assert(s.state==OM_NEAR && s.reason==OM_OK);
        OM_Step(&s,c,1,bandValue[ch],bandValue[ch],106);assert(s.reason==OM_SEQUENCE);
    }
    /* Observed 1778 and higher non-rail values remain NEAR on both IR channels. */
    const unsigned highValues[]={902,1005,1006,1778,4094};
    for(unsigned ch=1;ch<3;++ch) for(unsigned i=0;i<sizeof highValues/sizeof highValues[0];++i) {
        OM_Unknown(&s,OM_SENSOR);
        OM_Step(&s,&obstacleConfig[ch],1,highValues[i],highValues[i],100);
        assert(s.state==OM_NEAR && s.reason==OM_OK);
        OM_Step(&s,&obstacleConfig[ch],1,4095,highValues[i],101);
        assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
        OM_Step(&s,&obstacleConfig[ch],1,highValues[i],4095,102);
        assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
    }
    puts("PASS IR empty view: both IR lower bounds 200, 155/199 rejected, 3 fresh samples, duplicates, conservative band startup/recovery, 1778/high NEAR, rails, invalid and backward samples");
    return 0;
}
