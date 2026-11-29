"""Check the station's original attack camera, timers and destination states on each retail package."""
import argparse
from pathlib import Path
import struct
import UnityPy
from check_station_story import bundle

DESTINATIONS = {"Scream":"Scream","Scream2":"Scream2",
                "ScreamWardrobe2":"fnaf_panda_to_screamer_wardrobe",
                "ScreamWardrobe3":"fnaf_panda_to_screamer_wardrobe2"}


def verify(package):
    env=UnityPy.load(bundle(package))
    station=next(a for a in env.assets if a.name=="level2")
    variants=0
    for actor in ("Wolf","Cat3","Owl2"):
        owner=next(o.read() for o in station.objects.values() if o.type.name=="GameObject" and o.read().m_Name==actor)
        parts={x.component.type.name:x.component for x in owner.m_Component if x.component.type.name!="MonoBehaviour"}
        source=next(x.component.deref() for x in owner.m_Component if x.component.type.name=="MonoBehaviour"
                    and x.component.deref().read(check_read=False).m_Script.read().m_ClassName in ("Animatronic","Owl","Cat"))
        data=source.get_raw_data()
        nodes=[parts["Transform"].read()]
        while nodes:
            n=nodes.pop()
            if n.m_GameObject.read().m_Name=="Cam_locator":break
            nodes.extend(p.read() for p in n.m_Children)
        else:raise AssertionError(actor+" missing the stock camera locator")
        a=parts["Animator"].read()
        assert a.m_Enabled
        c=a.m_Controller.read()
        labels=dict(c.m_TOS)
        destinations=set()
        for sm in c.m_Controller.m_StateMachineArray:
            states=[p.data for p in sm.data.m_StateConstantArray]
            for st in states:
                for tr in st.m_TransitionConstantArray:
                    t=tr.data
                    if t.m_DestinationState>=len(states):continue
                    for cond in t.m_ConditionConstantArray:
                        name=labels.get(cond.data.m_EventID)
                        if cond.data.m_ConditionMode==1:
                            destinations.add((name,labels.get(states[t.m_DestinationState].m_FullPathID)))
        for param,dest in DESTINATIONS.items():
            target=struct.pack("<I",len(param))+param.encode()
            before=data.find(target)
            if actor=="Owl2" and "Wardrobe" in param:
                assert before==-1
                continue
            assert before>=0 and (param,"Base Layer.Locomotion."+dest) in destinations,(actor,param)
            offset=(before+len(target)+3)&~3
            duration,*values=struct.unpack_from("<7f3i",data,offset)
            parenting,apply_offset,hide=values[-3:]
            assert duration>0 and apply_offset==1
            assert (parenting==1)==(hide==0)
            if hide==0:assert duration==1
            assert struct.unpack_from("<q",data,before-8)[0]!=0
            variants+=1
    return variants


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages",type=Path,nargs="+")
    for package in parser.parse_args().packages:
        print(f"{package.name}: {verify(package)} original screamer states, clips, timers and camera offsets verified")
