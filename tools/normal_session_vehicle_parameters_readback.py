"""Independent raw VehicleParameters comparison. No gameplay or value repair.

Source extents were checked against pinned configuration save/load instructions.
Native offsets below are a separate declaration-based ABI requirement; receiving
must compile the observer guards. No C++ exporter or generated map is imported.
"""
from evidence import require
from normal_session_native_readback import u32, u64

FIELDS = {
    'friction_curve': (0x20,512), 'steering_curve': (0x258,512),
    'mass': (0x220,4), 'com_a': (0x224,4), 'com_b': (0x228,4), 'com_height': (0x22c,4),
    'wheelbase': (0x230,4), 'track_front': (0x234,4), 'track_rear': (0x238,4),
    'length': (0x23c,4), 'width': (0x240,4), 'height': (0x244,4), 'ride_height': (0x248,4),
    'brake_bias': (0xd5c,4), 'brake_acceleration': (0xd58,4),
    'steering_max': (0x24c,4), 'steering_acceleration': (0x250,4), 'steering_sensitivity': (0x254,4),
    'rpm_max': (0x45c,4), 'rpm_idle': (0x460,4), 'rpm_limit': (0x464,4),
    'engine_decay': (0x468,4), 'max_torque': (0x46c,4), 'torque_curves': (0x470,2048),
    'drive_mode': (0xc70,4), 'gear_count': (0xc74,4), 'manual_gears': (0xc78,4),
    'final_drive': (0xc7c,4), 'shift_time': (0xca0,4), 'efficiency': (0xca4,4), 'power_split': (0xca8,4),
    'ratios': (0xc80,32), 'drag_coefficient': (0xcac,4), 'lift_coefficient': (0xcb0,4), 'frontal_area': (0xcb4,4),
    'turbo_acceleration': (0xd60,4), 'turbo_max': (0xd64,4), 'turbo_decay': (0xd68,4), 'turbo_scale': (0xd6c,4),
    'turbo_curve': (0xd70,512), 'turbo_energy_threshold': (0xf74,4), 'turbo_consumption': (0xf70,4),
    'fuel_capacity': (0xf78,4), 'fuel_unit_mass': (0xf7c,4), 'fuel_consumption': (0xf80,4),
    'consumption_curve': (0xf84,512), 'refuel_rate': (0x1184,4),
    'digital_steering': (0x1188,512), 'digital_brake': (0x1388,512),
    'analog_steering': (0x1588,512), 'analog_brake': (0x1788,512), 'velocity_steering': (0x1988,512),
    'launch_time': (0x1b94,4), 'launch_tolerance': (0x1b98,4), 'launch_speed': (0x1b9c,4),
    'max_pitch_speed': (0x1ba0,4), 'max_yaw_speed': (0x1ba4,4),
}
TYRE_FIELDS = {
    'radius': (0xcb8,16), 'pressure': (0xcbc,16), 'static_friction': (0xcc0,16), 'kinetic_friction': (0xcc4,16),
    'travel_in': (0xcf8,24), 'damping_in': (0xcfc,24), 'stiffness_in': (0xd00,24),
    'travel_out': (0xd04,24), 'damping_out': (0xd08,24), 'stiffness_out': (0xd0c,24),
}

def native_layout():
    """Independent declaration order, all fields align to four bytes."""
    fields=[]
    def add(names,width=4):fields.extend((name,width) for name in names.split())
    add('friction_curve steering_curve',512)
    add('mass com_a com_b com_height wheelbase track_front track_rear length width height ride_height')
    add('brake_bias brake_acceleration steering_max steering_acceleration steering_sensitivity')
    add('rpm_max rpm_idle rpm_limit engine_decay max_torque');add('torque_curves',2048)
    add('drive_mode gear_count manual_gears final_drive shift_time efficiency power_split');add('ratios',32)
    add('drag_coefficient lift_coefficient frontal_area');add('tyres',160)
    add('turbo_acceleration turbo_max turbo_decay turbo_scale');add('turbo_curve',512)
    add('turbo_energy_threshold turbo_consumption fuel_capacity fuel_unit_mass fuel_consumption')
    add('consumption_curve',512);add('refuel_rate')
    add('digital_steering digital_brake analog_steering analog_brake velocity_steering',512)
    add('launch_time launch_tolerance launch_speed max_pitch_speed max_yaw_speed')
    result={};offset=0
    for name,width in fields:
        require(name not in result,'duplicate parameter ABI member')
        result[name]=(offset,width);offset+=width
    require(offset==7032,'VehicleParameters native ABI size')
    return result

NATIVE=native_layout()
TYRE_NATIVE={name:i*4 for i,name in enumerate('radius pressure static_friction kinetic_friction travel_in damping_in stiffness_in travel_out damping_out stiffness_out'.split())}
NATIVE_SIZE=7032
SOURCE_BASE=0x49a1f8
SOURCE_STRIDE=0x7724
OWNER_COUNT=582
UNREPRESENTED=((0x458,4),(0x1b88,12))

def parameters_members():
    """name, retail offset, byte width, native offset; one whole raw field each."""
    result=[]
    for name,(offset,width) in FIELDS.items():
        native,size=NATIVE[name];require(size==width,'parameter ABI member size '+name)
        result.append((name,offset,width,native))
    for tyre in range(4):
        for name,(offset,stride) in TYRE_FIELDS.items():
            result.append((f'tyre/{tyre}/'+name,offset+tyre*stride,4,NATIVE['tyres'][0]+tyre*40+TYRE_NATIVE[name]))
    require(len(result)==97,'complete parameter member count')
    return result

def parameters_extents():
    return [{'name':f'vehicle-parameters/vehicle/{slot}/'+name,
             'address':SOURCE_BASE+slot*SOURCE_STRIDE+offset,'bytes':size}
            for slot in range(6) for name,offset,size,_ in parameters_members()]

class VehicleParametersCompare:
    def __init__(self,base,observations):
        self.base,self.obs=base,observations
        self.used=set();self.hosts=[]

    def get(self,key,size):
        require(key in self.obs,'missing parameter observation '+key)
        value=self.obs[key];require(len(value.data)==size,'parameter observation width '+key)
        self.used.add(key);return value

    def metadata(self,key,size):
        value=self.get(key,size)
        require(value.address==0,'parameter metadata claimed as native owner '+key)
        return u64(value.data) if size==8 else u32(value.data)

    def execute(self):
        bank=self.metadata('bank/address',8);count=self.metadata('bank/count',4);stride=self.metadata('bank/native-stride',4)
        require(count==6 and stride==NATIVE_SIZE and 0<bank<=2**64-count*stride,'actual parameter bank shape')
        allocations=self.base.snapshot.allocations
        require(len(allocations)<=self.base.snapshot.allocation_limit,'owner allocation limit exceeded; never truncate parameters')
        owners={a.name:a for a in allocations};expected=parameters_extents();names={e['name'] for e in expected}
        require(len(owners)==len(allocations),'duplicate owner labels')
        prefix='vehicle-parameters/'
        require({name for name in owners if name.startswith(prefix)}==names,'unexpected parameter source owner set')
        aliases=[a.name for a in self.base.snapshot.aliases if a.name.startswith(prefix)]
        require(len(aliases)==OWNER_COUNT and set(aliases)=={name+'/actualNative' for name in names},'unexpected parameter alias set')
        compared=0;addresses=[]
        for slot in range(6):
            native=bank+slot*stride;source=SOURCE_BASE+slot*SOURCE_STRIDE;key=f'vehicle/{slot}/'
            require(self.metadata(key+'address',8)==native,'parameter slot identity');addresses.append(native)
            for offset,width in UNREPRESENTED:
                require(all(source+offset+width<=a.address or a.address+len(a.data)<=source+offset for a in allocations),
                        'unrepresented parameter source gap was filled '+key+hex(offset))
            for name,offset,width,native_offset in parameters_members():
                value=self.get(key+name,width);host=native+native_offset;guest=source+offset;wire=prefix+key+name
                require(value.address==host,'parameter field is not its actual native owner '+key+name)
                owner=owners[wire]
                require((owner.address,len(owner.data))==(guest,width),'parameter owner extent '+wire)
                require(len(owner.claims)==1,'parameter owner overlays '+wire);claim=owner.claims[0]
                require((claim.offset,claim.length,claim.origin,claim.name)==(0,width,2,wire),'parameter live provenance '+wire)
                for begin,end,original,label in list(self.base.hosts)+self.hosts:
                    if host<end and begin<host+width:
                        require(guest-host==original-begin,'conflicting parameter native identity '+wire+' '+label)
                self.base.compare(guest,value.data,wire)
                self.base.alias(wire+'/actualNative',guest,width,owner_address=guest,owner_length=width,one_past=False)
                self.hosts.append((host,host+width,guest,wire));compared+=width
        require(self.used==set(self.obs),'unconsumed parameter observations '+str(sorted(set(self.obs)-self.used)))
        self.base.hosts.extend(self.hosts)
        return {'passed':True,'parameter_observations':len(self.used),'parameter_source_bytes_compared':compared,
                'parameter_native_stride':stride,'parameter_vehicle_addresses':addresses,
                'normal_parent_calls':0,'complete_normal_parent_codec':False}
