"""Independent typed VehicleState readback; no execution, values or padding repair."""
from evidence import require
from normal_session_native_readback import u32,u64

# Independent retail layout. The parser never imports C++ exporter tables.
FIELDS={
 'position':(0x1bac,16),'previous_position':(0x1bbc,16),'orientation':(0x1bcc,64),'incremental':(0x1c0c,64),'secondary_rotation':(0x1c4c,64),
 'basis_x':(0x1cbc,16),'basis_z':(0x1cdc,16),'basis_y_w':(0x1cd8,4),'velocity':(0x1c8c,12),'velocity_w':(0x1c98,4),
 'previous_velocity':(0x1c9c,12),'previous_velocity_w':(0x1ca8,4),'acceleration':(0x1cac,12),'up':(0x1ccc,12),
 'total_speed':(0x1cec,4),'speed':(0x1cf0,4),'steering':(0x1cf4,4),'throttle':(0x1cf8,4),'rpm':(0x1cfc,4),
 'engine_output':(0x1d00,4),'engine_output_scale':(0x1d04,4),'engine_output_curve':(0x1d08,512),
 'torque':(0x1f08,4),'torque_curve':(0x1f0c,4),'gear':(0x1f10,4),'clutch':(0x1f14,4),'downshift_ticks':(0x1f1c,4),
 'drag_force':(0x1f20,4),'lift_force':(0x1f24,4),'drive_force':(0x1f28,4),'air_factor':(0x1fd0,4),
 'previous_contact_class':(0x1fd4,4),'contact_class':(0x1fd8,4),'contact_hold':(0x1fdc,4),
 'turbo_active':(0x2250,4),'turbo_rpm':(0x2254,4),'turbo_force':(0x2258,4),'fuel':(0x2270,4),
 'control_flags':(0x22b4,16),'input':(0x22aa,10),'previous_shift':(0x22a4,1),'previous_stunt':(0x22a5,1),
 'contact_counter':(0x71ec,4),'airborne_ticks':(0x71fc,4),'brake_ramp':(0x229c,4),'steering_ramp':(0x2298,4),
 'brake_signal':(0x28a8,4),'steering_boost':(0x22c4,4),'mass_override':(0x762c,4),'performance_multiplier':(0x2634,4),
 'auxiliary_displacement':(0x2308,16),'previous_auxiliary_displacement':(0x2318,16),'auxiliary_velocity':(0x2328,16),
 'score':(0x260c,4),'air_score_rate':(0x2610,4),'launch_score':(0x2614,4),'stunt_statistics':(0x2584,64),
 'launch_effect_level':(0x2260,4),'launch_effect_strength':(0x2264,4),'launch_effect_timer':(0x2268,4),
 'launch_event':(0x2394,4),'launch_event_strength':(0x2398,4),'stunt_meter':(0x2678,4),
 'gear_changed':(0x23a0,4),'energy_exempt':(0x24e0,4),'upgrade_active':(0x2640,4),'upgrade_condition':(0x2660,4),
 'energy':(0x2570,4),'energy_capacity':(0x2574,4),'effective_mass':(0x2618,4),'effective_com_height':(0x261c,4),
 'suspension':(0x2240,16),'body_heave':(0x288c,4),'body_pitch':(0x2890,4),'body_roll':(0x2894,4),'average_load':(0x2898,4),'average_grip':(0x289c,4),
 'front_axle_position':(0x284c,16),'rear_axle_position':(0x285c,16),'front_axle_velocity':(0x286c,16),'rear_axle_velocity':(0x287c,16),'special_mode':(0x7648,4),
}
STUNT_FIELDS={
 'phase_indices':(0x6da4,16),'history_and_balance':(0x6db4,1040),'flip_phase':(0x71c4,4),'flip_timer':(0x71c8,4),'flip_up':(0x71cc,16),
 'drift_ticks':(0x71dc,4),'slipstream_ticks':(0x71e0,4),'roof_ticks':(0x71e4,4),'inversion_timer':(0x71e8,4),'inversion_latch':(0x7700,4),
 'active':(0x71f0,4),'previous_active':(0x71f4,4),'previous_contact_counter':(0x71f8,4),
 'accumulated_angles':(0x7204,16),'angular_velocity':(0x7214,16),'angular_acceleration':(0x7224,16),
 'launch_tick':(0x7234,4),'launch_height':(0x7238,4),'maximum_height':(0x723c,4),'height_level':(0x7240,4),
 'launch_state':(0x7244,4),'landing_pending':(0x7248,4),'landing_counter':(0x724c,4),'landing_hold':(0x7250,4),'score_hold':(0x7254,4),
 'chain_count':(0x7258,4),'displayed_chain_count':(0x725c,4),'chain_decay_active':(0x7260,4),'chain_decay_timer':(0x7264,4),
}
WHEEL_FIELDS={
 'acceleration':(0,4),'speed':(4,4),'slip':(8,4),'load':(12,4),'reference_load':(16,4),'lateral_speed':(20,4),
 'rolling_force':(28,4),'grip_usage':(48,4),'static_friction':(52,4),'kinetic_friction':(56,4),'contact_countdown':(112,4),
 'surface_grip':(132,4),'surface_roughness':(136,4),'surface_rolling':(140,4),'contact_normal':(76,16),
}
COUNTERS=(0x33c4,0x3504,0x391c,0x3920,0x2f18,0x3130,0x2ad4,0x2cf0)

# Independent MSVC native ABI specification, wholly separate from retail
# offsets. All constituent types have alignment4 except the byte input.
# This order must match the current pinned VehicleState declaration. Receiving
# requires compiled sizeof/offsetof guards and the independent raw observer.
def scalars(names):return [(name,4,4) for name in names.split()]
def vectors(names,size=16):return [(name,size,4) for name in names.split()]
def layout(fields):
    result={};offset=0
    for name,size,alignment in fields:
        require(name not in result,'duplicate native ABI field '+name)
        offset=(offset+alignment-1)//alignment*alignment;result[name]=(offset,size);offset+=size
    return result,(offset+3)//4*4

WHEEL_NATIVE,WHEEL_SIZE=layout(scalars('acceleration speed slip load reference_load lateral_speed rolling_force grip_usage static_friction kinetic_friction contact_countdown surface_grip surface_roughness surface_rolling braking_signal')+vectors('contact_normal'))
STUNT_NATIVE,STUNT_SIZE=layout([('phase_indices',16,4),('history_and_balance',1040,4)]+scalars('flip_phase flip_timer')+vectors('flip_up')+
 scalars('drift_ticks slipstream_ticks roof_ticks inversion_timer inversion_latch active previous_active previous_contact_counter')+
 vectors('accumulated_angles angular_velocity angular_acceleration')+scalars('launch_tick launch_height maximum_height height_level launch_state landing_pending landing_counter landing_hold score_hold chain_count displayed_chain_count chain_decay_active chain_decay_timer'))
NATIVE,STATE_SIZE=layout(vectors('position previous_position')+vectors('orientation incremental secondary_rotation',64)+vectors('basis_x basis_z')+
 scalars('basis_y_w velocity_w previous_velocity_w')+vectors('previous_velocity acceleration velocity up',12)+
 scalars('total_speed speed steering throttle rpm engine_output engine_output_scale')+[('engine_output_curve',512,4)]+
 scalars('torque torque_curve gear clutch downshift_ticks drag_force lift_force drive_force air_factor previous_contact_class contact_class contact_hold')+
 [('wheels',4*WHEEL_SIZE,4)]+scalars('turbo_active turbo_rpm turbo_force energy energy_capacity fuel score air_score_rate launch_score')+
 [('stunt_statistics',64,4)]+scalars('launch_effect_level launch_effect_strength launch_effect_timer launch_event launch_event_strength stunt_meter')+
 [('control_flags',16,4),('input',10,1),('previous_shift',1,1),('previous_stunt',1,1)]+
 scalars('contact_counter brake_ramp steering_ramp brake_signal airborne_ticks steering_boost')+
 [('camera_effects',32,4),('stunt',STUNT_SIZE,4)]+scalars('mass_override performance_multiplier')+
 vectors('auxiliary_displacement previous_auxiliary_displacement auxiliary_velocity')+
 scalars('gear_changed energy_exempt upgrade_active upgrade_condition effective_mass effective_com_height average_grip')+
 [('suspension',16,4)]+scalars('body_heave body_pitch body_roll average_load')+
 vectors('front_axle_position rear_axle_position front_axle_velocity rear_axle_velocity')+scalars('special_mode'))

def physics_members():
    """Wire members per vehicle: name, source offset, size, raw key, raw offset,
    native raw-member offset, raw-member size. No values are generated here."""
    result=[]
    for name,(offset,size) in FIELDS.items():
        native,width=NATIVE[name];require(width==size,'physics scalar ABI width '+name)
        result.append((name,offset,size,name,0,native,width))
    for name,(offset,size) in STUNT_FIELDS.items():
        native,width=STUNT_NATIVE[name];require(width==size,'physics stunt ABI width '+name)
        result.append(('stunt/'+name,offset,size,'stunt/'+name,0,NATIVE['stunt'][0]+native,width))
    for wheel in range(4):
        fields=dict(WHEEL_FIELDS,braking_signal=(0,4))
        for name,(offset,size) in fields.items():
            native,width=WHEEL_NATIVE[name];require(width==size,'physics wheel ABI width '+name)
            source=0x2cf4+wheel*4 if name=='braking_signal' else 0x1fe0+wheel*0x98+offset
            key=f'wheel/{wheel}/'+name
            result.append((key,source,size,key,0,NATIVE['wheels'][0]+wheel*WHEEL_SIZE+native,width))
    for i,source in enumerate(COUNTERS):result.append((f'camera_effects/{i}',source,4,'camera_effects',i*4,NATIVE['camera_effects'][0],32))
    return result

def physics_extents():
    return [{'name':f'physics/vehicle/{slot}/'+name,'address':0x49a1f8+slot*0x7724+offset,'bytes':size}
            for slot in range(6) for name,offset,size,*_ in physics_members()]

class PhysicsCompare:
    def __init__(self,base,observations):self.base,self.obs=base,observations;self.used=set();self.hosts=[];self.vehicle_addresses=[]
    def get(self,key,size):
        require(key in self.obs,'missing physics observation '+key);value=self.obs[key]
        require(len(value.data)==size,'physics observation width '+key);self.used.add(key);return value
    def metadata(self,key,size):
        value=self.get(key,size);require(value.address==0,'physics metadata claimed as owner '+key)
        return u64(value.data) if size==8 else u32(value.data)
    def execute(self):
        bank=self.metadata('bank/address',8);count=self.metadata('bank/count',4);stride=self.metadata('bank/native-stride',4)
        require(count==6 and stride==STATE_SIZE and 0<bank<=2**64-count*stride,'physics actual native bank shape')
        expected=physics_extents();owners={a.name:a for a in self.base.snapshot.allocations};names={r['name'] for r in expected}
        require({name for name in owners if name.startswith('physics/')}==names,'unexpected physics source owners')
        require({a.name for a in self.base.snapshot.aliases if a.name.startswith('physics/')}=={name+'/actualNative' for name in names},'unexpected physics native aliases')
        compared=0
        for slot in range(6):
            native=bank+slot*stride;key=f'vehicle/{slot}/';guest=0x49a1f8+slot*0x7724
            require(self.metadata(key+'address',8)==native,'physics slot is not its actual bank record');self.vehicle_addresses.append(native)
            for name,offset,size,raw_key,raw_offset,native_offset,raw_size in physics_members():
                value=self.get(key+raw_key,raw_size);host=native+native_offset
                require(value.address==host,'physics observation is not actual field '+key+raw_key)
                source=guest+offset;wire='physics/'+key+name;owner=owners[wire]
                require((owner.address,len(owner.data))==(source,size),'physics owner extent '+wire)
                require(len(owner.claims)==1,'physics field has overlays '+wire);claim=owner.claims[0]
                require((claim.offset,claim.length,claim.origin,claim.name)==(0,size,2,wire),'physics raw owner provenance '+wire)
                begin=host+raw_offset
                for previous,end,original,label in list(self.base.hosts)+self.hosts:
                    if begin<end and previous<begin+size:require(source-begin==original-previous,'physics conflicting native owner '+wire+' '+label)
                self.base.compare(source,value.data[raw_offset:raw_offset+size],wire)
                self.base.alias(wire+'/actualNative',source,size,owner_address=source,owner_length=size,one_past=False)
                self.hosts.append((begin,begin+size,source,wire));compared+=size
        require(self.used==set(self.obs),'unconsumed physics observations '+str(sorted(set(self.obs)-self.used)))
        self.base.hosts.extend(self.hosts)
        return {'passed':True,'physics_observations':len(self.used),'physics_source_bytes_compared':compared,
                'physics_native_stride':stride,'physics_vehicle_addresses':self.vehicle_addresses,
                'normal_parent_calls':0,'complete_normal_parent_codec':False}
