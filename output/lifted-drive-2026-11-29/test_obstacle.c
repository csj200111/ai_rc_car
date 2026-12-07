#include <assert.h>
#include <stdio.h>
#include "ObstacleMonitor.h"
int main(void)
{
    for (unsigned c=0;c<3;++c) {
        const ObstacleConfig *cfg=&obstacleConfig[c];
        ObstacleState s={0};
        unsigned band=(cfg->nearAt+cfg->farAt)/2;
        OM_Step(&s,cfg,1,band,band,1);
        assert(s.state==OM_UNKNOWN && s.reason==OM_BAND);
        OM_Step(&s,cfg,1,cfg->nearAt,cfg->nearAt,2);
        assert(s.state==OM_NEAR && s.reason==OM_OK);
        OM_Step(&s,cfg,1,band,band,3); assert(s.state==OM_NEAR);
        OM_Step(&s,cfg,1,cfg->farAt,cfg->farAt,4);
        assert(s.state==OM_NEAR && s.reason==OM_CONFIRM && s.farCount==1);
        for(unsigned i=0;i<1000;++i) OM_Step(&s,cfg,1,cfg->farAt,cfg->farAt,4);
        assert(s.farCount==1); /* No main-loop confirmation with old data. */
        OM_Step(&s,cfg,1,band,band,5); assert(s.farCount==0);
        for(unsigned q=6;q<9;++q) OM_Step(&s,cfg,1,cfg->farAt,cfg->farAt,q);
        assert(s.state==OM_FAR && s.reason==OM_OK);
        OM_Step(&s,cfg,1,band,band,9); assert(s.state==OM_FAR);
        OM_Step(&s,cfg,1,cfg->nearAt,cfg->nearAt,10); assert(s.state==OM_NEAR);
        OM_Step(&s,cfg,0,cfg->nearAt,cfg->nearAt,10);
        assert(s.state==OM_UNKNOWN && s.reason==OM_SENSOR);
        for(unsigned q=65534;q<=65535;++q) OM_Step(&s,cfg,1,cfg->farAt,cfg->farAt,(uint16_t)q);
        assert(s.state==OM_UNKNOWN);
        OM_Step(&s,cfg,1,cfg->farAt,cfg->farAt,0); assert(s.state==OM_FAR);
        OM_Step(&s,cfg,1,cfg->farAt,cfg->farAt,65535);
        assert(s.state==OM_UNKNOWN && s.reason==OM_SEQUENCE);
        OM_Step(&s,cfg,1,cfg->minimum-1,cfg->minimum-1,1);
        assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
        OM_Step(&s,cfg,1,cfg->maximum+1,cfg->maximum+1,2);
        assert(s.state==OM_UNKNOWN && s.reason==OM_RANGE);
        OM_Step(&s,cfg,1,cfg->minimum,cfg->minimum,3); assert(s.reason!=OM_RANGE);
        OM_Step(&s,cfg,1,cfg->maximum,cfg->maximum,4); assert(s.reason!=OM_RANGE);
        if(c) {
            OM_Step(&s,cfg,1,0,cfg->farAt,5); assert(s.reason==OM_RANGE);
            OM_Step(&s,cfg,1,4095,cfg->farAt,6); assert(s.reason==OM_RANGE);
        }
    }
    puts("PASS obstacle boundaries, hysteresis, unknown recovery, three fresh samples, duplicates, sequence wrap/backward, range/rail exclusion");
}
