"""Independent decoder for raw race/HUD observations, without game execution.

Compose RaceCompare with the model, frame, camera and UI readers. This module
does not claim complete source-state coverage or qualify a normal-parent call.
"""
import struct
from evidence import require
from normal_session_native_readback import u32,u64,pack


# Source field offsets independently listed here; no exporter or generated C++
# map is read to decide the expected layout.
VEHICLE_FIELDS={
    'active':(0x1ba8,4),'control_enabled':(0x2278,4),'control_kind':(0x227c,4),'saved_camera_mode':(0x22c8,4),
    'race_index':(0x23a4,4),'previous_progress':(0x23a8,4),'current_progress':(0x23ac,4),
    'progress':(0x23b0,4),'previous_fraction':(0x23b8,4),'lap_index':(0x23bc,4),
    'lap_timer':(0x23c4,4),'split_timer':(0x23c8,4),'race_timer':(0x23cc,4),
    'stunt_score':(0x23d0,4),'best_lap_ticks':(0x23d4,4),'total_ticks':(0x23d8,4),'lap_times':(0x23dc,96),
    'spline_index':(0x24a4,4),'progress_crossing':(0x24a8,4),'place':(0x24ac,4),
    'respawn_position':(0x24b0,16),'respawn_heading':(0x24c0,16),'route_right':(0x24d0,16),
    'finish_state':(0x24e4,4),'stopped':(0x24e8,4),'timing26a8':(0x26a8,4),
    'event7678':(0x7678,4),'automatic_drive':(0x767c,4),'start_countdown':(0x7688,4),
    'notice_active':(0x76f0,4),'notice_ticks':(0x76f4,4),'respawn_requested':(0x763c,4),
    'collision_hold':(0x7640,4),'input_hold':(0x7644,4),'pending_reset':(0x7680,4),
    'opposing_direction_ticks':(0x7634,4),'unsafe_contact_ticks':(0x7638,4),
    'previous_projection':(0x23b4,4),'record_improved':(0x23c0,4),'lap_time_24':(0x243c,4),
    'lap_scores':(0x2440,100),'checkpoint_index':(0x24ec,4),'checkpoint_times':(0x24f0,40),
    'personal_checkpoint_times':(0x2518,40),'record_checkpoint_times':(0x2540,40),
    'startup_2280':(0x2280,4),'startup_768c':(0x768c,100),
    'camera/orbit':(0x22cc,16),'camera/target':(0x22dc,16),'camera/angles':(0x22ec,16),
    'camera/distance':(0x22fc,4),'camera/approach_scale':(0x2300,4),'camera/adaptive_distance':(0x2304,4),
}
GLOBAL_FIELDS={
    'hud_margin_x':0x6244fc,'hud_margin_y':0x624500,
    'clock/game_mode':0x60f2b0,'clock/phase':0x60f2b4,'clock/countdown_pending':0x60f2c8,'clock/rolling_state':0x60f2cc,
    'clock/race_mode':0x60eff0,'clock/remaining_ticks':0x60eff4,'clock/lap_count':0x60eff8,'clock/course_length':0x60f010,
    'record/previous_lap_ticks':0x60effc,'record/lap_ticks':0x60f000,'record/score':0x60f008,
    'tick/simulation':0x612cfc,'tick/scheduled':0x612d00,'tick/observed':0x612d04,'tick/increment':0x612d08,
    'ranking/count':0x612d10,'text/remaining':0x4835dc,'text/language':0x612944,
}


class RaceCompare:
    def __init__(self, base, observations):
        self.base,self.obs=base,observations
        self.used=set();self.gaps=[];self.compared=0;self.hosts=list(base.hosts)

    def get(self,key):
        require(key in self.obs,'missing race observation '+key)
        self.used.add(key);return self.obs[key]

    def number(self,key):
        value=self.get(key).data;require(len(value)==4,'race scalar width '+key);return u32(value)

    def present(self,key):
        value=self.number(key);require(value in (0,1),'race optional discriminator '+key);return bool(value)

    def host(self,begin,size,guest,key):
        require(begin and size,'race native owner identity '+key)
        for start,end,source,name in self.hosts:
            if begin<end and start<begin+size:
                require(guest-begin==source-start,'race native owner mapped twice '+key+' '+name)
        self.hosts.append((begin,begin+size,guest,key))

    def field(self,key,guest,size,offset=0):
        value=self.get(key);require(0<=offset and offset+size<=len(value.data),'race observed field extent '+key)
        self.base.compare(guest,value.data[offset:offset+size],'race/'+key)
        self.host(value.address+offset,size,guest,key);self.compared+=size

    def whole(self,key,guest,size):
        require(len(self.get(key).data)==size,'race complete native field extent '+key)
        self.field(key,guest,size)

    def pointer(self,name,guest,target,size):
        self.base.compare(guest,pack(target),name);self.compared+=4
        if target:self.base.alias(name+'/target',target,size)

    def gap(self,key,guest,size):
        value=self.get(key);require(len(value.data)==size,'unmapped native field extent '+key)
        require(all(guest+size<=a.address or a.address+len(a.data)<=guest for a in self.base.snapshot.allocations),
                'race gap was silently filled '+key)
        self.gaps.append({'observation':key,'address':guest,'size':size,'native_bytes':value.data.hex()})

    def execute(self):
        for slot in range(8):self.whole(f'vehicle/{slot}/configuration',0x49a1f8+slot*0x7724,32)
        replay=self.get('replay-bank');require(len(replay.data)==6*0x19d00,'complete native replay bank')
        self.host(replay.address,len(replay.data),0x4d5cc0,'replay-bank');expected=replay.data
        for slot in range(6):
            at=slot*0x19d00+0x10;target=u32(replay.data,at)
            require(target==0 or 0x4d5d40<=target<=0x4d5cc0+len(replay.data),'actual replay source cursor outside bank')
            if target:self.base.alias(f'race/replay-cursor/{slot}/target',target,0,
                owner_address=0x4d5cc0,owner_length=len(replay.data),one_past=target==0x4d5cc0+len(replay.data))
        self.base.compare(0x4d5cc0,expected,'race/full-replay-bank');self.compared+=len(expected)
        for slot in range(6):
            base=0x49a1f8+slot*0x7724;key=f'vehicle/{slot}/'
            for name,(offset,size) in VEHICLE_FIELDS.items():self.whole(key+name,base+offset,size)
            for name,offset in [('route_indices',0x2644),('route_fractions',0x2648)]:
                require(len(self.get(key+name).data)==12,'complete route fields')
                for i in range(3):self.field(key+name,base+offset+i*8,4,i*4)
            present=self.present(key+'recording/present');record=self.number(key+'recording/slot')
            require(record<6 and (present or record==0),'recording raw identity')
            self.pointer(f'race/vehicle/{slot}/recording',base+0x7268,0x4d5cc0+record*0x19d00 if present else 0,0x80 if present else 0)
        for slot in range(4):
            base=0x498248+slot*0x74c;key=f'hud/{slot}/'
            self.whole(key+'overlay',base+0x1e8,40);self.whole(key+'countdown_active',base+0x210,4);self.whole(key+'countdown_ticks',base+0x214,4)
            for name,size in [('elements',18*24),('active',16*4),('phase',16*4),('value',17*4)]:require(len(self.get(key+name).data)==size,'complete HUD array '+name)
            for i in range(18):
                at=base+0x220+i*36
                for native,source in [(0,0),(4,4),(8,20),(12,24),(16,28),(20,32)]:self.field(key+'elements',at+source,4,i*24+native)
                if i==0:
                    for name,source in [('countdown_enabled',8),('countdown_value',12),('countdown_phase',16)]:self.whole(key+name,at+source,4)
                elif i==6:
                    self.whole(key+'respawn_state',at+8,4);self.field(key+'value',at+12,4,5*4);self.whole(key+'respawn_phase',at+16,4)
                else:
                    index=i-1 if i<6 else i-2
                    self.field(key+'active',at+8,4,index*4);self.field(key+'value',at+12,4,(i-1)*4);self.field(key+'phase',at+16,4,index*4)
            for i in range(8):
                at=base+0x4ac+i*84;prefix=key+f'notice/{i}/'
                for name,offset,size in [('remaining',0,4),('initial',4,4),('tick',8,4),('text',12,64),('audience',80,4)]:self.whole(prefix+name,at+offset,size)
                self.gap(prefix+'source_vehicle',at+76,4)
        selected=self.number('selected_hud');require(selected<4,'native selected HUD identity')
        self.pointer('race/selected-hud',0x61b740,0x498248+selected*0x74c+0x210,4)
        for key,address in GLOBAL_FIELDS.items():self.whole(key,address,4)
        require(self.number('ranking/count')<=6,'native ranking count')
        for i in range(6):
            present=self.present(f'ranking/{i}/present');slot=self.number(f'ranking/{i}/slot')
            require(slot<6 and (present or slot==0),'native ranking slot')
            self.pointer(f'race/ranking/{i}',0x612d14+i*4,0x49a1f8+slot*0x7724 if present else 0,4 if present else 0)
            at=0x60f02c+i*100;key=f'car/{i}/'
            self.gap(key+'word00_unmapped',at,4);self.gap(key+'word04_unmapped',at+4,4)
            self.whole(key+'model',at+8,4);self.whole(key+'settings',at+12,24);self.whole(key+'name',at+36,64)
        current=self.number('current_vehicle');require(current<6,'native physical cursor')
        self.pointer('race/current-vehicle',0x4d5bb8,0x49a1f8+current*0x7724,4)
        self.whole('text/arena',0x60f6a0,0x3000);arena=self.get('text/arena')
        # Native descriptor order is evidence of an unmapped source structure;
        # its source descriptor has a different size and cannot be raw-copied.
        order=self.get('text/descriptor_order_unmapped');require(len(order.data)==105*4,'native text descriptor order width')
        self.gaps.append({'observation':'text/descriptor_order_unmapped','address':0x60f350,'native_bytes':len(order.data),'source_layout_unmapped':True})
        for i in range(105):
            key=f'text/handle/{i}/';present=self.present(key+'present');offset=self.number(key+'offset');address=u64(self.get(key+'address').data)
            require((offset<0x3000 and address==arena.address+offset) if present else offset==address==0,'native text handle identity')
            self.pointer('race/'+key[:-1],0x6127a0+i*4,0x60f6a0+offset if present else 0,1 if present else 0)
        require(self.used==set(self.obs),'unconsumed race observations '+str(sorted(set(self.obs)-self.used)))
        return {'passed':True,'race_native_observations':len(self.used),'race_source_bytes_compared':self.compared,
                'explicit_unmapped_observations':self.gaps,'complete_normal_parent_codec':False,
                'full_normal_parent_calls':0,'source_executions':0,'native_executions':0}
