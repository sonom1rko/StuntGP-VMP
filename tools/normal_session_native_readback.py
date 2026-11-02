"""Independent native observation parser and pre-call wire comparison.

Native getter observations never contain mapped addresses. Mapping is derived
here from pinned PMD layouts and observed full-width object identities. No
decoded data is written into a Session, source image, EXE or emulator.
"""
import argparse,dataclasses,json,struct
from pathlib import Path
from evidence import ROOT,require,sha
from normal_session_owner_codec import Reader,parse,read_wire

@dataclasses.dataclass(frozen=True)
class Observation:
    address:int
    data:bytes

def observations(raw):
    r=Reader(raw);require(r.take(8)==b'SGNOBS01','observation schema');n=r.u32();require(0<n<=100000,'observation count');out={}
    for _ in range(n):
        key=r.text();address=struct.unpack('<Q',r.take(8))[0];size=r.u32();require(size<=64*1024*1024 and key not in out,'observation size/key');out[key]=Observation(address,r.take(size))
    require(r.at==len(raw),'observation trailing bytes');return out

def u32(b,at=0):return struct.unpack_from('<I',b,at)[0]
def u64(b):require(len(b)==8,'native pointer width');return struct.unpack('<Q',b)[0]
def pack(value):return struct.pack('<I',value)
def inspect(raw):
    obs=observations(raw);count=u32(obs['model-count'].data)
    return {'observations':len(obs),'bytes':sum(len(v.data) for v in obs.values()),'models':[{'handle':i,'name':obs[f'model/{i}/name'].data.decode(),'identity':u32(obs[f'model/{i}/identity'].data)} for i in range(count)],
            'queue_nonnull_identities':{q:[{'record':i//84,'identity':hex(u32(obs[q+'/records'].data,i))} for i in range(0,len(obs[q+'/records'].data),84) if u32(obs[q+'/records'].data,i)] for q in ('regular','background')}}

class Compare:
    def __init__(self,snapshot,obs,root):
        self.snapshot,self.obs,self.root=snapshot,obs,root;self.used=set();self.expected={};self.hosts=[];self.model_addresses={};self.checked_bytes=0;self.aliases={a.name:a for a in snapshot.aliases};self.alias_count=0;self.live_bytes=0
        self.checked_aliases=set();self.coverage={a.id:bytearray(len(a.data)) for a in snapshot.allocations}
    def get(self,key):self.used.add(key);return self.obs[key]
    def number(self,key):b=self.get(key).data;require(len(b)==4,'scalar width '+key);return u32(b)
    def register(self,key,guest):
        v=self.get(key)
        if not v.data:return
        require(v.address>0,'native owner without identity '+key)
        for host,end,source,name in self.hosts:
            if v.address<end and host<v.address+len(v.data):
                require(guest-v.address==source-host,'overlapping native views map differently '+key+' '+name)
        self.hosts.append((v.address,v.address+len(v.data),guest,key))
    def pointer(self,p):
        if not p:return 0
        matches={guest+p-host for host,end,guest,_ in self.hosts if host<=p<end};require(len(matches)==1,'unresolved/ambiguous observed native address '+hex(p));return matches.pop()
    def matrix(self,token):
        if token==0:return 0
        if token==1:return 0x61c468
        require(2<=token<2+384*64 and (token-2)%64==0,'native matrix token');return 0x61c7cc+token-2
    def pose(self,b,part):
        require(len(b)==80,'pose extent');b=bytearray(b)
        for at in ((64,68) if part else (68,72)):struct.pack_into('<I',b,at,self.matrix(u32(b,at)))
        return b
    def compare(self,address,b,key):
        require(bool(b),'empty comparison '+key);actual=self.snapshot.read(address,len(b));require(actual==b,'native/wire mismatch '+key+' at '+hex(address));self.checked_bytes+=len(b)
        owner=self.snapshot.containing(address,len(b));at=address-owner.address;coverage=self.coverage[owner.id]
        require(not any(coverage[at:at+len(b)]),'overlapping byte qualification '+key);coverage[at:at+len(b)]=bytes([1])*len(b)
    def alias(self,name,address,length,*,owner_address=None,owner_length=None,one_past=None):
        a=self.aliases[name];require((a.address,a.length)==(address,length),'wrong alias '+name)
        owner=self.snapshot.owner(a.owner_id)
        if owner_address is not None:require(owner.address==owner_address,'wrong physical alias owner '+name)
        if owner_length is not None:require(len(owner.data)==owner_length,'wrong physical alias extent '+name)
        if one_past is not None:require(a.one_past==one_past,'wrong physical alias boundary '+name)
        if length==0 and owner_address is None:
            candidates=[v for v in self.snapshot.allocations if v.address<=address<=v.address+len(v.data)]
            require(len(candidates)==1,'ambiguous boundary alias requires explicit owner '+name)
        self.alias_count+=1
        require(name not in self.checked_aliases,'duplicate alias qualification '+name);self.checked_aliases.add(name)
    def generated_bindings(self):
        self.generated={}
        for label,base in (('sprite',0x70000000),('strip',0x71000000)):
            for name,offset in (('headers',0),('indices',0x10000),('positions',0x20000),('attributes',0x30000)):
                self.generated[label+'/'+name]=base+offset
        self.generated.update({'sprite/part-transform':0x4788c0,'sprite/normals':0x4788b0,'sprite/bound-vertices':0x5da220,'sprite/texture-word':0x5da230,
            'sprite/right':0x5da1e0,'sprite/up':0x5da1f0,'sprite/forward':0x5da200,'sprite/previous-polygons':0x6249b0,
            'strip/part-transform':0x474820,'strip/normals':0x570ad8,'strip/texture-names':0x5712e0,'strip/bound-tail':0x5712ec,
            'strip/texture-id':0x5712fc,'strip/field-f0':0x5712f0,'strip/field-f4':0x5712f4,'strip/field-f8':0x5712f8})
        for key,guest in self.generated.items():self.register(key,guest)
        self.model_addresses.update({0xffffffff:0x70050000,0xfffffffe:0x71050000})
    def generated_compare(self):
        require(u64(self.get('strip/registry-headers-address').data)==self.get('strip/headers').address,'registry uses a different strip owner')
        for key,address in self.generated.items():
            data=self.get(key).data
            self.compare(address,self.pose(data,True) if key.endswith('/part-transform') else data,key)
        for label,base,pose in (('sprite',0x70000000,0x4788c0),('strip',0x71000000,0x474820)):
            d=bytearray(104);p=bytearray(64)
            def field(target,offset,key):
                data=self.get(label+'/'+key).data;target[offset:offset+len(data)]=data
            def ptr(target,offset,value):struct.pack_into('<I',target,offset,value)
            field(d,2,'model-flags');outer=self.pointer(u64(self.get(label+'/outer-address').data));ptr(d,12,outer)
            if outer:self.alias(label+'-outer-target',outer,80)
            ptr(d,0x24,1)
            pointers={0x28:0x4788b0 if label=='sprite' else 0x570ad8,0x2c:base,0x30:base+0x30000,0x34:base+0x20000,0x38:base+0x10000,0x3c:pose,
                0x40:0x4788a8 if label=='sprite' else 0x5712d8,0x44:base+0x40000,0x48:base+0x40000,0x4c:base+0x40000,0x50:base+0x40000,0x54:base+0x40000,
                0x60:0x5da230 if label=='sprite' else 0x5712fc}
            for offset,value in pointers.items():ptr(d,offset,value)
            field(p,0,'part-flags');field(p,2,'part-flags02');ptr(p,8,pose)
            if label=='strip':
                for key,offset in (('model-field20',0x20),('model-field22',0x22)):field(d,offset,key)
                for key,offset in (('part-field20',0x20),('part-field22',0x22)):field(p,offset,key)
            field(p,0x24,'polygons');field(p,0x26,'vertices' if label=='sprite' else 'corners');field(p,0x28,'corners' if label=='sprite' else 'vertices')
            for offset,value in ((0x2c,base+0x30000),(0x30,base+0x20000),(0x34,base)):ptr(p,offset,value)
            self.compare(base+0x50000,d,label+' full descriptor');self.compare(base+0x40000,p,label+' full part')
            for slot in range(4):self.alias(label+f'-lod-view-{slot}',base+0x40000,64)
            roots=b''.join(pack(base+i*0x10000) for i in range(6));self.compare(0x5da234 if label=='sprite' else 0x571300,roots,label+' allocation roots')
            self.compare(0x636418 if label=='sprite' else 0x636428,pack(base+0x50000),label+' resource binding')
            present=self.number(label+'/bound-present');index=self.number(label+'/bound-index');require(present in (0,1) and index==0,'generated nullable bound index')
            address=0 if not present else (0x5da220 if label=='sprite' else 0x5712e0)
            if label=='sprite':require(self.pointer(u64(self.get(label+'/bound-target-address').data))==address,'sprite bound resolves to different live owner')
            else:
                require(self.pointer(self.get('strip/texture-names').address)==0x5712e0 and self.pointer(self.get('strip/bound-tail').address)==0x5712ec,'strip bound fragments lost source identity')
                if address:self.alias('strip-bound-target',address,16)
            self.compare(0x4788a8 if label=='sprite' else 0x5712d8,pack(address),label+' bound table')
        cursors=[]
        for key,offset,stride,capacity in (('header-bytes',0,1,4096),('index-count',0x10000,2,2048),('position-count',0x20000,16,2048),('attribute-count',0x30000,16,2048)):
            n=self.number('sprite/'+key);require(n<=capacity,'sprite cursor capacity');cursors.append(0x70000000+offset+n*stride)
        cursors.extend((0x70040000,0x70050000));self.compare(0x5da24c,b''.join(pack(p) for p in cursors),'sprite full cursor roots')
        self.alias('strip-texture-names',0x5712e0,12);self.alias('strip-bound-tail',0x5712ec,4)
    def finalize(self):
        """Close one complete wire comparison after every owner reader ran.

        This checks represented allocations and aliases only. A caller must
        separately reject known source gaps and unresolved observations; an
        allocation inventory is not proof of a complete original call.
        """
        require(self.checked_aliases==set(self.aliases),'unchecked aliases: '+str(sorted(set(self.aliases)-self.checked_aliases)[:20]))
        missing=[{'name':a.name,'address':a.address,'unchecked_bytes':len(a.data)-sum(self.coverage[a.id])}
                 for a in self.snapshot.allocations if not all(self.coverage[a.id])]
        require(not missing,'unchecked physical allocation bytes: '+str(missing[:20]))
        return {'represented_bytes_compared':self.checked_bytes,'aliases_checked':len(self.checked_aliases)}

    def execute(self,finish=True,*,camera=None):
        # The only accepted PMD extension comes from the independent Camera
        # factory bound to this exact comparison and model observation set.
        # Never accept caller-supplied replacement bytes or a forged plan.
        camera_plan=None
        if camera is not None:
            from normal_session_camera_readback import CameraCompare
            require(type(camera) is CameraCompare and camera.base is self,'camera factory belongs to another model comparison')
            camera_plan=camera.expected_pmd_patches()
        camera_plan_applied=False
        # Register the physical queue/pose owners before resolving any outer.
        for q,base in (('regular',0x62f5d8),('background',0x632cf8)):self.register(q+'/records',base)
        for key,base in (('matrix-arena',0x61c7cc),('shared-identity',0x61c468),('template-pose',0x4864e8)):self.register(key,base)
        self.generated_bindings()
        count=self.number('model-count');layouts=[];imports=json.loads((self.root/'evidence/import-lock.json').read_text(encoding='utf-8'))['files'];pmd_pins={};case_paths={n.casefold():n for n in imports}
        for i in range(count):
            key=f'model/{i}/';name=self.get(key+'name').data.decode();identity=self.number(key+'identity');path=case_paths[f'data/retail/meshdata/{name}.PMD'.casefold()];raw=(self.root/path).read_bytes();require(sha(raw)==imports[path],'PMD import drift');pmd_pins[path]=imports[path]
            base=0x60000000+i*0x400000;section=lambda h:328+u32(raw,h);size=lambda h:u32(raw,h+0x94);d=section(0x4c);part_base=section(0x48);parts=u32(raw,d+0x24);self.model_addresses[identity]=base+d
            require(self.number(key+'maximum-detail')==u32(raw,d+0x58),'maximum LOD mismatch')
            for label,h in (('headers',0x24),('indices',0x30),('normals',0x20),('transforms',0x44)):
                require(len(self.get(key+label).data)==size(h),'full native table length '+key+label);self.register(key+label,base+section(h))
            bounds=self.get(key+'bound-indices').data;require(len(bounds)==size(0x40),'bound table size')
            for b in range(len(bounds)//4):self.register(key+'bound/'+str(b),base+section(0x3c)+u32(bounds,b*4)*16)
            for slot in range(4):
                first=u32(raw,d+0x48+slot*4);lkey=key+f'lod/{slot}/';self.number(lkey+'index');require(self.number(lkey+'part-count')==parts,'part count mismatch')
                for j in range(parts):
                    p=part_base+(first+j)*64;pk=lkey+f'part/{j}/'
                    for label,off,h,stride in (('vertices',0x30,0x2c,16),('coordinates',0x2c,0x28,16),('headers',0x34,0x24,8)):
                        self.register(pk+label,base+section(h)+u32(raw,p+off)*stride)
                    require(self.get(pk+'transform').address==self.get(key+'transforms').address+u32(raw,p+8)*80,'native transform alias')
            layouts.append((key,identity,base,raw,d,part_base,parts))
        # Physical PMDs stay whole. Each current field is compared to a separate
        # raw getter observation. Remaining authored bytes are checked against
        # the pinned PMD, with explicit provenance, never a comparison mask.
        for model_index,(key,identity,base,raw,d,part_base,parts) in enumerate(layouts):
            expected=bytearray(raw);covered=bytearray(len(raw));occupied=[];section=lambda h:328+u32(raw,h)
            def put(at,b,label):
                require(at>=0 and at+len(b)<=len(expected),'expected field outside PMD')
                if b:
                    # Identical-byte writes still occupy source provenance.
                    # Shared LOD views may repeat an equal field, but cannot
                    # silently overwrite a disagreeing native observation.
                    require(not any(c and old!=new for c,old,new in zip(covered[at:at+len(b)],expected[at:at+len(b)],b)),
                            'conflicting expected PMD views '+key+label)
                    occupied.append((at,len(b)))
                expected[at:at+len(b)]=b;covered[at:at+len(b)]=bytes([1])*len(b)
            def field(label,at):put(at,self.get(key+label).data,label)
            for label,at in (('flags02',2),('ambience',4),('vector10',0x10),('bounds20',0x20),('current-detail',0x5c),('previous-detail',0x64)):field(label,d+at)
            outer=self.pointer(u64(self.get(key+'outer-address').data));put(d+12,pack(outer),'outer')
            if outer:self.alias(f'model-{identity}-'+self.get(key+'name').data.decode()+'-outer-target',outer,80)
            for h,offset in ((0x20,0x28),(0x24,0x2c),(0x28,0x30),(0x2c,0x34),(0x30,0x38),(0x44,0x3c),(0x40,0x40),(0x48,0x44),(0x38,0x60)):put(d+offset,pack(base+section(h)),'descriptor pointer')
            for label,h in (('headers',0x24),('indices',0x30),('normals',0x20)):field(label,section(h))
            transforms=self.get(key+'transforms').data;put(section(0x44),b''.join(self.pose(transforms[j:j+80],True) for j in range(0,len(transforms),80)),'transforms')
            bounds=self.get(key+'bound-indices').data
            for j in range(len(bounds)//4):
                bkey=key+'bound/'+str(j);target=base+section(0x3c)+u32(bounds,j*4)*16;require(self.pointer(self.get(bkey).address)==target,'bound alias');put(section(0x40)+j*4,pack(target),'bound pointer');put(target-base,self.get(bkey).data,'bound bytes')
            for slot in range(4):
                first=u32(raw,d+0x48+slot*4);target=base+part_base+first*64;put(d+0x48+slot*4,pack(target),'LOD pointer')
                self.alias(f'model-{identity}-'+self.get(key+'name').data.decode()+f'-lod-view-{slot}',target,parts*64)
                for j in range(parts):
                    p=part_base+(first+j)*64;pk=key+f'lod/{slot}/part/{j}/'
                    for label,off in (('flags',0),('flags02',2),('word04',4),('pivot',16),('bounds20',0x20)):put(p+off,self.get(pk+label).data,label)
                    put(p+8,pack(self.pointer(self.get(pk+'transform').address)),'transform pointer')
                    for label,off,h,stride in (('vertices',0x30,0x2c,16),('coordinates',0x2c,0x28,16),('headers',0x34,0x24,8)):
                        target=base+section(h)+u32(raw,p+off)*stride;put(p+off,pack(target),'part pointer');put(target-base,self.get(pk+label).data,label)
            for label,h in (('spatial/bounds',0x7c),('spatial/vertices',0x80),('spatial/polygons',0x84),('spatial/nodes',0x88)):
                if key+label in self.obs:field(label,section(h))
            name_count=self.number(key+'name-count')
            for j in range(name_count):
                target=328+u32(raw,section(0x38)+j*4);field('name/'+str(j),target);put(section(0x38)+j*4,pack(base+target),'name pointer')
            if camera_plan is not None and model_index==camera_plan.model_index:
                require((identity,base,len(raw),sha(raw))==(camera_plan.model_identity,camera_plan.guest_base,camera_plan.pmd_size,camera_plan.pmd_sha256),
                        'camera plan no longer matches actual model registry')
                expected=camera_plan.apply(model_index,raw,expected,occupied_ranges=tuple(occupied))
                for patch in camera_plan.patches:covered[patch.offset:patch.offset+len(patch.data)]=bytes([1])*len(patch.data)
                camera_plan_applied=True
            self.compare(base,expected,key+'full-original-layout');self.live_bytes+=sum(covered)
        require(camera_plan is None or camera_plan_applied,'camera plan model was not compared')
        self.generated_compare()
        # Complete queue records include stale poses beyond the terminator.
        self.model_addresses[0]=0
        for q,base in (('regular',0x62f5d8),('background',0x632cf8)):
            records=self.get(q+'/records').data;require(len(records)==168*84,'queue extent');expected=bytearray()
            for j in range(168):
                off=j*84;identity=u32(records,off);require(identity in self.model_addresses,'generated model mapping still required: '+hex(identity));expected+=pack(self.model_addresses[identity])+self.pose(records[off+4:off+84],False);self.alias(f'{q}-pose-{j}',base+off+4,80)
            self.compare(base,expected,q+' full queue');present=self.number(q+'/cursor-present');index=self.number(q+'/cursor-index');require(present in (0,1) and index<168,'queue cursor');self.compare(0x4955e0+(4 if q=='background' else 0),pack(base+index*84 if present else 0),q+' cursor')
        for label,base in (('matrix-arena',0x61c7cc),('shared-identity',0x61c468)):self.compare(base,self.get(label).data,label)
        self.compare(0x4864e8,self.pose(self.get('template-pose').data,False),'template pose')
        selected=self.get('selected-lod')
        for i in range(6):
            for suffix in ('car','shadow'):
                identity=self.number(f'physical/{i}/'+suffix)
                if identity:self.alias(f'physical-{i}-{suffix}',self.model_addresses[identity],104)
                if identity and suffix=='car':
                    model_key=next(k for k,token,*_ in layouts if token==identity);actual=self.get(model_key+'current-detail');require(actual.address==selected.address+i*4 and actual.data==selected.data[i*4:i*4+4],'sole selected LOD owner');self.alias(f'selected-lod-{i}',self.model_addresses[identity]+0x5c,4)
        for index,label in enumerate(('track','sky')):
            identity=self.number(label);require(u32(self.get('background/records').data,index*84)==identity,'background model owner')
        require(self.used==set(self.obs),'unconsumed native observations: '+str(sorted(set(self.obs)-self.used)[:20]))
        if finish:self.finalize()
        return {'passed':True,'models':count,'pmd_files':pmd_pins,'full_image_bytes_compared':self.checked_bytes,'explicit_live_or_relocated_pmd_bytes':self.live_bytes,'observations_consumed':len(self.used),'aliases_checked':self.alias_count,'normal_parent_calls':0,'original_runs':0,'complete_normal_parent_codec':False}

def main():
    p=argparse.ArgumentParser();p.add_argument('capture',type=Path);p.add_argument('--inspect',action='store_true');p.add_argument('--out',type=Path);a=p.parse_args()
    before=(a.capture/'native-observations-before.bin').read_bytes()
    if a.inspect:result=inspect(before)
    else:
        require(before==(a.capture/'native-observations-after.bin').read_bytes(),'observed native mutation');wire=read_wire(a.capture/'native-owners.bin');s=parse(wire);require(len(s)==1,'pre-call snapshot count');result=Compare(s[0],observations(before),ROOT).execute();result.update({'wire_sha256':sha(wire),'native_observations_sha256':sha(before)})
    if a.out:
        require(not a.out.exists(),'fresh readback output');a.out.parent.mkdir(parents=True,exist_ok=True);a.out.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result))

if __name__=='__main__':main()
