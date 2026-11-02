"""Independent actual vehicle visual owner decoder, no execution or repair.

All source addresses are stated here independently of the C++ output codec.
Model pointers resolve through observed native registry identities. This is a
component of full normal-parent comparison, never a substitute for that call.
"""
from evidence import require
from normal_session_native_readback import u32,u64,pack

PRESENTATION={
    'presentation/3134':(0x3134,4),'presentation/33c8':(0x33c8,4),'presentation/3508':(0x3508,4),
    'presentation/3924':(0x3924,4),'presentation/3928':(0x3928,4),
    'presentation/idle_hold':(0x7614,4),'presentation/idle_interval':(0x7618,4),
    'model/position':(0x26b8,16),'model/scale':(0x26c8,16),'model/target':(0x26d8,16),'model/up':(0x26e8,16),
    'model/word2708':(0x2708,4),'model/body_rotation':(0x270c,64),
}
PHYSICAL={
    'trails/speed':(0x351c,1024),'trails/input_word':(0x28a0,4),'segments':(0x315c,288),
    'effects/phase':(0x225c,4),'effects/enabled':(0x226c,4),'effects/brake':(0x28a4,4),'effects/route':(0x7684,4),'effects/glow':(0x28b4,8),
    'anchor/position':(0x3138,16),'anchor/forward':(0x3148,16),'anchor/extent':(0x3158,4),
    'shadow/factor392c':(0x392c,4),'shadow/factor3930':(0x3930,4),'shadow/position':(0x3934,16),'shadow/normal':(0x3944,16),'shadow/forward':(0x3954,16),
}
PAIRS={
    'a':((0x2d14,0x2f2c),512),'b':((0x28d0,0x2aec),512),
    'input_a':((0x2d04,0x2f1c),16),'input_b':((0x28c0,0x2adc),16),
    'cursor_a':((0x2f14,0x312c),4),'cursor_b':((0x2ad0,0x2cec),4),'available_b':((0x28bc,0x2ad8),4),
    'scale':((0x32b0,0x33f0),16),'trail':((0x32c0,0x3400),256),'cursor':((0x33c0,0x3500),4),
    'anchor_available':((0x328c,0x33cc),4),'anchor_position':((0x3290,0x33d0),16),'anchor_scale':((0x32a0,0x33e0),16),
}

def visual_extents():
    """Expected physical wire partitions, not a native capture or qualification."""
    result=[]
    def add(name,address,size):result.append({'name':name,'address':address,'bytes':size})
    for slot in range(8):
        base=0x49a1f8+slot*0x7724;key=f'visual/vehicle/{slot}/'
        for name,(offset,size) in PRESENTATION.items():add(key+name,base+offset,size)
        for offset in (0x26b0,0x26b4,0x26f8,0x26fc,0x2700,0x2704):add(key+hex(offset),base+offset,4)
        for i in range(4):
            for name,offset,size in [('center',0x201c+i*0x98,16),('previous',0x2070+i*0x98,4),('current',0x2074+i*0x98,4),('rotation',0x274c+i*64,64)]:add(key+f'wheel/{i}/'+name,base+offset,size)
        if slot>=6:continue
        for name,(offset,size) in PHYSICAL.items():add(key+name,base+offset,size)
        for i in range(2):
            for name,(offsets,size) in PAIRS.items():add(key+f'pair/{i}/'+name,base+offsets[i],size)
        for i in range(4):
            at=base+0x3964+i*0xd10
            for name,offset,size in [('header',0,12),('last-corner',12,4),('segments',16,64*52)]:add(key+f'skid/{i}/'+name,at+offset,size)
    add('visual/model-basis',0x4d5b30,64);add('visual/random',0x4959c0,4)
    return result

class VisualCompare:
    def __init__(self,base,observations):
        self.base,self.obs=base,observations;self.used=set();self.compared=0

    def get(self,key):
        require(key in self.obs,'missing visual observation '+key);self.used.add(key);return self.obs[key]

    def number(self,key):
        data=self.get(key).data;require(len(data)==4,'visual scalar width '+key);return u32(data)

    def host(self,address,size,guest,key):
        require(address and size,'visual actual native identity '+key)
        for begin,end,source,name in self.base.hosts:
            if address<end and begin<address+size:require(guest-address==source-begin,'visual duplicate native owner '+key+' '+name)
        self.base.hosts.append((address,address+size,guest,key))

    def field(self,key,address,size,offset=0):
        value=self.get(key);require(0<=offset and offset+size<=len(value.data),'visual native field extent '+key)
        self.host(value.address+offset,size,address,key)
        self.base.compare(address,value.data[offset:offset+size],'visual/'+key);self.compared+=size

    def whole(self,key,address,size):
        require(len(self.get(key).data)==size,'visual whole owner extent '+key);self.field(key,address,size)

    def pointer(self,name,address,target,extent):
        self.base.compare(address,pack(target),name);self.compared+=4
        if target:self.base.alias(name+'/target',target,extent)

    def matrix(self,token):
        if token==0:return 0
        if token==1:return 0x61c468
        require(2<=token<2+384*64 and (token-2)%64==0,'visual matrix outside actual arena')
        return 0x61c7cc+token-2

    def execute(self):
        for slot in range(8):
            at=0x49a1f8+slot*0x7724;key=f'vehicle/{slot}/';wire=f'visual/vehicle/{slot}/'
            for name,(offset,size) in PRESENTATION.items():self.whole(key+name,at+offset,size)
            for label,offset in [('body',0x26b0),('shadow',0x26b4)]:
                prefix=key+'model/'+label+'/';present=self.number(prefix+'present');identity=self.number(prefix+'identity')
                handle=u64(self.get(prefix+'handle').data);detail=u64(self.get(prefix+'detail_address').data)
                require(present in (0,1),'visual model discriminator')
                if present:
                    require(handle<self.base.number('model-count'),'visual model handle outside registry')
                    model=f'model/{handle}/';require(identity!=0 and identity==self.base.number(model+'identity'),'visual model registry identity')
                    require(detail==self.base.get(model+'current-detail').address,'visual model owner identity')
                    target=self.base.model_addresses[identity]
                else:
                    require(handle==identity==detail==0,'visual null model carries identity');target=0
                self.pointer(wire+label,at+offset,target,104 if target else 0)
            tail=self.get(key+'model/tail');require(len(tail.data)==16,'visual complete template tail')
            self.field(key+'model/tail',at+0x26f8,4,0);self.field(key+'model/tail',at+0x2704,4,12)
            for i in (1,2):
                self.host(tail.address+i*4,4,at+0x26f8+i*4,key+'model/tail')
                target=self.matrix(u32(tail.data,i*4));self.pointer(wire+f'template-matrix/{i}',at+0x26f8+i*4,target,64 if target else 0)
            for i in range(4):
                prefix=key+f'wheel/{i}/'
                self.whole(prefix+'center',at+0x201c+i*0x98,16);self.whole(prefix+'previous',at+0x2070+i*0x98,4)
                self.whole(prefix+'current',at+0x2074+i*0x98,4);self.whole(prefix+'rotation',at+0x274c+i*64,64)
            if slot>=6:continue
            for name,(offset,size) in PHYSICAL.items():self.whole(key+name,at+offset,size)
            for i in range(2):
                for name,(offsets,size) in PAIRS.items():self.whole(key+f'pair/{i}/'+name,at+offsets[i],size)
            for i in range(4):
                prefix=key+f'skid/{i}/';source=at+0x3964+i*0xd10
                self.whole(prefix+'header',source,12);self.whole(prefix+'segments',source+16,64*52)
                present=self.number(prefix+'present');index=self.number(prefix+'index');address=u64(self.get(prefix+'address').data)
                require(present in (0,1),'visual skid discriminator')
                corners=self.base.get('strip/attributes');require(len(corners.data)==512*16,'visual complete shared corners')
                if present:
                    require(index<512 and address==corners.address+index*16,'visual skid points outside actual shared corners')
                    target=0x71030000+index*16;require(self.base.pointer(address)==target,'visual skid pointer owner disagreement')
                else:
                    require(index==address==0,'visual absent skid pointer carries identity');target=0
                self.pointer(wire+f'skid/{i}/last-corner',source+12,target,16 if target else 0)
        self.whole('model_basis',0x4d5b30,64);self.whole('random',0x4959c0,4)
        require(self.used==set(self.obs),'unconsumed visual observations '+str(sorted(set(self.obs)-self.used)))
        return {'passed':True,'visual_observations':len(self.used),'visual_bytes_compared':self.compared,
                'normal_parent_calls':0,'complete_normal_parent_codec':False}
