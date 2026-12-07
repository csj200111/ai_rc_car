"""Oriented obstacle geometry, continuous ray coverage, and clearance paths."""
import math
from collections import deque


def overlaps(position, yaw, length, width, box):
    x,y,angle,span=box
    car_axes=((math.cos(yaw),math.sin(yaw)),(-math.sin(yaw),math.cos(yaw)))
    axes=((math.cos(angle),math.sin(angle)),(-math.sin(angle),math.cos(angle)))
    dx,dy=position[0]-x,position[1]-y
    for ax,ay in (*car_axes,*axes):
        car=length/2*abs(ax*car_axes[0][0]+ay*car_axes[0][1])+width/2*abs(ax*car_axes[1][0]+ay*car_axes[1][1])
        obstacle=.07*abs(ax*axes[0][0]+ay*axes[0][1])+span/2*abs(ax*axes[1][0]+ay*axes[1][1])
        if abs(dx*ax+dy*ay)>car+obstacle:return False
    return True


def ray_gaps(boxes):
    # Expand each rectangle by an inscribed square of the car's inscribed
    # radius-8cm disk. Complete angular coverage proves every straight ray
    # collides even with this subset of the real 27.5x16cm footprint.
    intervals=[]
    for x,y,a,w in boxes:
        centre=math.atan2(y,x)
        angles=[]
        for dx in (-.07-.08/math.sqrt(2),.07+.08/math.sqrt(2)):
            for dy in (-w/2-.08/math.sqrt(2),w/2+.08/math.sqrt(2)):
                angle=math.atan2(y+dx*math.sin(a)+dy*math.cos(a),x+dx*math.cos(a)-dy*math.sin(a))
                angles.append(centre+math.atan2(math.sin(angle-centre),math.cos(angle-centre)))
        for offset in (-2*math.pi,0,2*math.pi,4*math.pi):
            lo,hi=max(0,min(angles)+offset),min(2*math.pi,max(angles)+offset)
            if hi>=lo:intervals.append((lo,hi))
    end=0;gaps=[]
    for lo,hi in sorted(intervals):
        if lo>end+1e-10:gaps.append((end,lo))
        end=max(end,hi)
    if end<2*math.pi-1e-10:gaps.append((end,2*math.pi))
    return gaps


def layout(phase=0, rotation=0, mirror=1, offset=0):
    boxes=[]
    for radius,count,span,shift in ((1.4,8,.45,0),(2.7,12,.70,phase)):
        for i in range(count):
            a=math.radians(360*i/count+shift)
            boxes.append([(radius+offset)*math.cos(a),(radius+offset)*math.sin(a),a,span])
    # Place the outer obstacles across every remaining straight-line opening.
    for lo,hi in ray_gaps(boxes):
        a=(lo+hi)/2;r=4+offset
        width=max(.45,2*(r-.07-.08/math.sqrt(2))*math.tan((hi-lo)/2+math.radians(1))-2*.08/math.sqrt(2))
        boxes.append([r*math.cos(a),r*math.sin(a),a,width])
    # Cross the forward/side corridors again at the outer layer; otherwise
    # an offset parallel straight path can survive the origin-ray check.
    for a in (0,math.pi/2,math.pi,3*math.pi/2):
        boxes.append([(4+offset)*math.cos(a),(4+offset)*math.sin(a),a,1.0])
    result=[]
    rot=math.radians(rotation)
    for x,y,a,w in boxes:
        y*=mirror;a*=mirror
        result.append([x*math.cos(rot)-y*math.sin(rot),x*math.sin(rot)+y*math.cos(rot),a+rot,w])
    assert not ray_gaps(result)
    return result


def clearance(boxes, x,y):
    nearest=float('inf')
    for bx,by,a,w in boxes:
        dx,dy=x-bx,y-by
        u=dx*math.cos(a)+dy*math.sin(a)
        v=-dx*math.sin(a)+dy*math.cos(a)
        nearest=min(nearest,math.hypot(max(0,abs(u)-.07),max(0,abs(v)-w/2)))
    return nearest


def path_to_exit(boxes, start=(0,0), padding=.25, spacing=.1):
    # Eight-connected grid, no corner cutting. Adjacent samples have a
    # clearance margin greater than half their separation from the body disk.
    extent=51;target=(48,0)
    start=tuple(round(v/spacing) for v in start)
    free={}
    def allowed(node):
        if max(abs(v) for v in node)>extent:return False
        if node not in free:free[node]=clearance(boxes,node[0]*spacing,node[1]*spacing)>=padding
        return free[node]
    queue=deque([start]);previous={start:None}
    while queue:
        node=queue.popleft()
        if node==target:
            path=[]
            while node is not None:
                path.append([node[0]*spacing,node[1]*spacing]);node=previous[node]
            return path[::-1]
        for dx,dy in ((1,0),(1,1),(1,-1),(0,1),(0,-1),(-1,0),(-1,1),(-1,-1)):
            nxt=(node[0]+dx,node[1]+dy)
            if nxt in previous or not allowed(nxt):continue
            if dx and dy and not (allowed((node[0]+dx,node[1])) and allowed((node[0],node[1]+dy))):continue
            previous[nxt]=node;queue.append(nxt)
    raise ValueError('No clearance path through staggered rings')
