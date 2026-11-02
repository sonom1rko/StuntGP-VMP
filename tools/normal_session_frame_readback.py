"""Independent native observations versus full model/frame owner wire, offline.

This compares actual captures only. It does not qualify a normal parent call.
"""
import argparse,json,struct
from pathlib import Path
from evidence import ROOT,require,sha
from normal_session_owner_codec import parse,read_wire
from normal_session_native_readback import Compare,observations,u32,u64,pack

class FrameCompare:
    def __init__(self,base,obs):
        self.base,self.obs=base,obs;self.used=set();self.hosts=[]
        for start,end,guest,name in base.hosts:self.hosts.append((start,end-start,1,1,guest,name))
    def get(self,key):self.used.add(key);return self.obs[key]
    def number(self,key):
        data=self.get(key).data;require(len(data)==4,'frame scalar width '+key);return u32(data)
    def wide(self,key):return u64(self.get(key).data)
    def host(self,key,guest,native_stride=1,source_stride=1):
        value=self.get(key);require(value.address and len(value.data)%native_stride==0,'frame native owner '+key)
        self.hosts.append((value.address,len(value.data)//native_stride,native_stride,source_stride,guest,key))
    def resolve(self,p,extent=0,one_past=False):
        if not p:require(extent==0,'null frame native span extent');return 0
        matches=set()
        for start,count,native_stride,source_stride,guest,_ in self.hosts:
            end=start+count*native_stride
            if not(start<=p<end or one_past and p==end) or extent>end-p:continue
            item,inner=divmod(p-start,native_stride)
            if native_stride!=source_stride and inner:continue
            matches.add(guest+item*source_stride+inner)
        require(len(matches)==1,'unresolved/ambiguous frame native pointer '+hex(p));return matches.pop()
    def scalar(self,key,source):self.base.compare(source,pack(self.number(key)),'frame/'+key)
    def pointer(self,key,source,target):
        self.base.compare(source,pack(target),key)
        if target:self.base.alias(key+'-target',target,0)
    def target(self,key,p,extent):
        target=self.resolve(p,extent,extent==0)
        if target:
            inside=self.base.snapshot.contains_address(target)
            if not inside:self.base.alias(key,target,0)
        return target
    def view(self,key,guest,count,stride):
        p=self.wide(key+'/address');actual_count=self.wide(key+'/count');actual_stride=self.number(key+'/native-stride')
        require(actual_count==count and actual_stride==stride,'frame view extent '+key)
        require(self.resolve(p,actual_count*actual_stride,actual_count==0)==guest,'frame view owner '+key)
    def indexed_pointer(self,kind,guest):
        key='indexed-'+kind;null=self.number(key+'-null');offset=self.wide(key+'-offset')
        require(null in (0,1),'indexed NULL flag '+kind)
        require(offset<=12288,'indexed offset outside actual owner '+kind)
        if null:
            require(offset==0 and not any(k.startswith(key+'-view/') for k in self.obs),'NULL indexed observation retains view/offset '+kind)
            return 0
        self.view(key+'-view',guest,12288,8)
        return guest+offset*4
    def packet_pointer(self,key,guest,stride):
        null=self.number(key+'-null');offset=self.wide(key+'-offset')
        require(null in (0,1),'packet NULL flag '+key)
        require(offset<=3072,'packet pointer outside actual owner '+key)
        if null:
            require(offset==0 and not any(k.startswith(key+'-view/') for k in self.obs),'NULL packet retains view/offset '+key)
            return 0
        self.view(key+'-view',guest,3072,stride)
        return guest+offset*20
    def packet_schema(self):
        prefixes=[f'packets/{p}/{kind}-' for p in range(4) for kind in ('base','current')]
        prefixes.extend(f'groups/{g}/{p}/first-' for g in range(4) for p in range(4))
        independent=any(k.startswith(tuple(prefixes)) for k in self.obs)
        if independent:
            legacy=[f'packets/{p}/count' for p in range(4)]
            legacy.extend(f'groups/{g}/{p}/{kind}' for g in range(4) for p in range(4) for kind in ('present','first'))
            require(not any(k in self.obs for k in legacy) and not any(k.startswith(tuple(f'packets/{p}/view/' for p in range(4))) for k in self.obs),'mixed packet observation schemas')
            require(all(prefix+'null' in self.obs and prefix+'offset' in self.obs for prefix in prefixes),'incomplete independent packet schema')
        return independent
    def execute(self,finish=True):
        vertices=0x72000000;attributes=0x72080000;headers=0x72090000;unused=0x720a0000;indexed=0x720b0000;light=0x72120000
        packet_bases=[0x720c0000+p*0x10000 for p in range(4)];spatial_bases=[0x72100000+p*0x10000 for p in range(2)];clip_vertices=vertices+12288*32
        arrays={'vertices':(vertices,15360*32),'clip/attributes':(attributes,3072*16),'clip/headers':(headers,1024*8),'clip/unused':(unused,1024*2),'clip/sequential':(0x6244a8,16*2),'light':(light,0x4800)}
        for key,(guest,size) in arrays.items():
            value=self.get(key);require(len(value.data)==size,'complete frame array '+key);self.host(key,guest);self.base.compare(guest,value.data,'frame/'+key)
        require(len(self.get('indexed/pointers').data)==12288*8,'native indexed owner capacity');self.host('indexed/pointers',indexed,8,4)
        packet_independent=self.packet_schema();packet_strides=[]
        for p,guest in enumerate(packet_bases):
            key=f'packets/{p}/owner';count=self.wide(key+'/count');stride=self.number(key+'/native-stride');address=self.wide(key+'/address')
            require(count==3072 and stride>=36 and address>0,'actual native packet owner shape');self.hosts.append((address,count,stride,20,guest,key))
            packet_strides.append(stride)
            if not packet_independent:self.view(f'packets/{p}/view',guest,3072,stride)
        for p,guest in enumerate(spatial_bases):
            key=f'spatial/{p}/owner';count=self.wide(key+'/count');stride=self.number(key+'/native-stride');address=self.wide(key+'/address')
            require(count==512 and stride==32 and address>0,'actual native spatial owner shape');self.hosts.append((address,count,stride,8,guest,key));self.view(f'spatial/{p}/view',guest,512,stride)
        for key,guest,count,stride in [('transformed-view',vertices,15360,32),('clip/attribute-view',attributes,3072,16),('clip/header-view',headers,1024,8),('clip/unused-view',unused,1024,2),('clip/vertex-view',clip_vertices,3072,32)]:self.view(key,guest,count,stride)
        # Old sealed observations remain readable; new independent observations
        # must not be mixed with the former span/count schema.
        if any(k.startswith(('indexed-base-','indexed-current-')) for k in self.obs):
            require('indexed-count' not in self.obs and not any(k.startswith('indexed-view/') for k in self.obs),'mixed indexed observation schemas')
            indexed_base=self.indexed_pointer('base',indexed)
            indexed_current=self.indexed_pointer('current',indexed)
        else:
            self.view('indexed-view',indexed,12288,8)
            count=self.number('indexed-count');require(count<=12288,'legacy indexed cursor bounds')
            indexed_base,indexed_current=indexed,indexed+count*4
        self.base.alias('frame-clip-vertex-view',clip_vertices,3072*32)
        pointers=struct.unpack('<12288Q',self.get('indexed/pointers').data)
        self.base.compare(indexed,b''.join(pack(self.resolve(p,32 if p else 0)) for p in pointers),'frame indexed pointers')
        packet_roots=[]
        for p,guest in enumerate(packet_bases):
            key=f'packets/{p}';raw=self.get(key+'/references').data;require(len(raw)==3072*8*8,'complete actual packet records');expected=bytearray()
            for i,r in enumerate(struct.iter_unpack('<8Q',raw)):
                prefix=f'frame-packets-{p}-{i}';h,ix,nix,at,nat,vs,nvs,mask=r;require(mask<=0xffffffff and nat%16==0,'native packet field width')
                values=[self.target(prefix+'-header-target',h,8 if h else 0),self.target(prefix+'-indices-target',ix,nix*2),self.target(prefix+'-attributes-target',at,nat),self.target(prefix+'-vertices-target',vs,nvs*32),mask]
                expected.extend(struct.pack('<5I',*values))
            self.base.compare(guest,expected,'frame complete packet pool '+str(p));total=self.number(key+'/total')
            if packet_independent:
                packet_roots.append(self.packet_pointer(key+'/base',guest,packet_strides[p]))
                current=self.packet_pointer(key+'/current',guest,packet_strides[p])
            else:
                count=self.number(key+'/count');require(count<=3072 and total<=3072,'legacy packet cursor/count bounds')
                packet_roots.append(guest);current=guest+count*20
            self.pointer(f'frame-packet-cursor-{p}',0x6243c0+p*8,current);self.base.compare(0x6243c4+p*8,pack(total),'frame total '+str(p))
            for group in range(4):
                rkey=f'groups/{group}/{p}';n=self.number(rkey+'/count')
                if packet_independent:first=self.packet_pointer(rkey+'/first',guest,packet_strides[p])
                else:
                    present=self.number(rkey+'/present');offset=self.number(rkey+'/first')
                    require(present in (0,1) and (offset<=3072 and n<=3072-offset if present else offset==n==0),'legacy group range bounds')
                    first=guest+offset*20 if present else 0
                self.pointer(f'frame-group-{group}-{p}-first',0x6243e0+group*32+p*8,first);self.base.compare(0x6243e4+group*32+p*8,pack(n),'group count '+rkey)
        for p,guest in enumerate(spatial_bases):
            key=f'spatial/{p}';raw=self.get(key+'/references').data;require(len(raw)==512*4*8,'complete spatial pair records');expected=bytearray()
            for i,(polygons,np,points,nv) in enumerate(struct.iter_unpack('<4Q',raw)):
                expected.extend(pack(self.target(f'frame-spatial-{p}-{i}-polygons-target',polygons,np*2)));expected.extend(pack(self.target(f'frame-spatial-{p}-{i}-vertices-target',points,nv*2)))
            self.base.compare(guest,expected,'complete spatial pairs '+str(p));count=self.number(key+'/count');require(count<=512,'spatial cursor bounds');self.pointer(f'frame-spatial-cursor-{p}',0x61c524+p*4,guest+count*8)
        roots=[(0x61c50c,vertices),(0x6244c8,attributes),(0x6244cc,headers),(0x6244d0,unused),(0x6244d4,clip_vertices),(0x61c5ec,indexed_base),(0x61c5fc,packet_roots[0]),(0x61c600,packet_roots[1]),(0x61c5f4,packet_roots[2]),(0x61c5f8,packet_roots[3]),(0x61c518,spatial_bases[0]),(0x61c51c,spatial_bases[1])]
        for source,target in roots:self.pointer('frame-root-'+str(source),source,target)
        self.pointer('frame-light-root',0x624530,light)
        self.pointer('frame-indexed-cursor',0x61c520,indexed_current)
        for key,name,source,base,stride,capacity in [('transformed-count','frame-transformed-cursor',0x61c510,vertices,32,15360),('remaining-first','frame-remaining-first',0x61c514,vertices,32,15360),('light-offset','frame-light-cursor',0x624574,light,1,0x4800)]:
            count=self.number(key);require(count<=capacity,'live frame cursor bounds '+key);self.pointer(name,source,base+count*stride)
        for p,(key,base,stride,capacity) in enumerate([('clip/attribute-count',attributes,16,3072),('clip/header-count',headers,8,1024),('clip/unused-count',unused,2,1024),('clip/vertex-count',clip_vertices,32,3072)]):
            count=self.number(key);require(count<=capacity,'live clipping cursor bounds '+key);self.pointer(f'frame-clip-cursor-{p}',0x6244d8+p*4,base+count*stride)
        active=self.wide('active-track-address');model_count=u32(self.base.obs['model-count'].data);matches=[]
        for i in range(model_count):
            address=self.wide('model-address/'+str(i))
            if active==address:matches.append(i)
        descriptor=part=0
        if active:
            require(len(matches)==1,'active track identity');i=matches[0];key=f'model/{i}/';identity=u32(self.base.obs[key+'identity'].data);descriptor=self.base.model_addresses[identity]
            name=self.base.obs[key+'name'].data.decode();raw=(ROOT/'data/retail/meshdata'/(name+'.PMD')).read_bytes();descriptor_offset=328+u32(raw,0x4c);part=0x60000000+i*0x400000+328+u32(raw,0x48)+u32(raw,descriptor_offset+0x48)*64
        self.pointer('frame-active-track',0x61c52c,descriptor);self.pointer('frame-active-track-base-part',0x61c530,part)
        for key,source in [('frame-stamp',0x61c508),('spatial-batch-count',0x61c550),('lighting-stride',0x62497c),('low-quality-initialized',0x57b41c),('accepted-models',0x6249ac)]:self.scalar(key,source)
        for key,source,size in [('model-view/local-camera',0x61c4e8,16),('model-view/normalized-camera',0x61c4f8,16),('model-view/matrix',0x61c428,64),('bound-matrix',0x577a90,64)]:
            data=self.get(key).data;require(len(data)==size,'matrix/vector full extent');self.base.compare(source,data,'frame/'+key)
        require(self.used==set(self.obs),'unconsumed frame observations '+str(sorted(set(self.obs)-self.used)))
        if finish:self.base.finalize()
        return {'passed':True,'frame_observations':len(self.used),'all_owner_bytes_compared':self.base.checked_bytes,'all_aliases_checked':len(self.base.checked_aliases),'packet_records':12288,'indexed_references':12288,'spatial_pairs':1024,'complete_normal_parent_codec':False,'normal_parent_calls':0,'original_runs':0}

def main():
    p=argparse.ArgumentParser();p.add_argument('capture',type=Path);p.add_argument('--out',type=Path,required=True);a=p.parse_args();require(not a.out.exists(),'fresh frame readback')
    model=(a.capture/'native-observations-before.bin').read_bytes();frame=(a.capture/'native-frame-before.bin').read_bytes();wire=read_wire(a.capture/'native-owners.bin')
    require(model==(a.capture/'native-observations-after.bin').read_bytes() and frame==(a.capture/'native-frame-after.bin').read_bytes(),'export changed actual observed owners')
    require(wire[:8] in (b'SGNOWN02',b'SGNOWN03'),'expected explicit frame codec version2/3');snapshots=parse(wire);require(len(snapshots)==1,'expected actual pre-call capture')
    base=Compare(snapshots[0],observations(model),ROOT);base.execute(finish=False);result=FrameCompare(base,observations(frame)).execute();result.update({'wire_sha256':sha(wire),'native_model_observations_sha256':sha(model),'native_frame_observations_sha256':sha(frame),'source_execution':False,'CXX_execution':False})
    a.out.parent.mkdir(parents=True,exist_ok=True);a.out.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result))
if __name__=='__main__':main()
