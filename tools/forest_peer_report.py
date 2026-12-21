"""Recompute Step 10.5 evidence. Run inside tools or pass the two paths explicitly."""
import argparse
import csv
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
from forest_dataset import load, require, validate, STREAMS


def signature(data, folder):
    """Exclude instrumentation only, including the extra sequence numbers it consumes."""
    proof = hashlib.sha256()
    for row in sorted((r for s in (*STREAMS, 'space') for r in data[s]), key=lambda r:r['seq']):
        r = dict(row)
        for k in ('run_id','seq','inference_ms','timing'):
            r.pop(k,None)
        if 'view' in r:
            r['view'] = dict(r['view'])
            r['view'].pop('peer_interests',None)
        proof.update(json.dumps(r, separators=(',',':')).encode())
    with (folder/'samples.csv').open() as f:
        for row in csv.DictReader(f):
            row.pop('wall_ms')
            row.pop('peak_kib')
            proof.update(json.dumps(row).encode())
    return proof.hexdigest()


def csv_out(file, rows):
    with file.open('w',newline='') as f:
        writer = csv.DictWriter(f,fieldnames=rows[0],lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)


def report(root, out):
    runs, evidence, timing, explanations, final = [], [], [], [], []
    signatures = {}
    invitation_checks = []
    for mode in ('active','watch','off'):
        for seed in range(101,105):
            folder = root/mode/f's{seed}'
            data = load(folder)
            validate(data)
            meta, total = data['manifest'], data['summary']
            require(meta['peer_interest']==mode and meta['social_seed']==seed and meta['trial']=='natural'
                    and total['end_ms']==3600000 and total['delivered']>0, 'natural 60 minute run')
            with (folder/'samples.csv').open() as f:
                samples = list(csv.DictReader(f))
            require(len(samples)==7202 and all(x['familiarity']=='10' for x in samples[:2]), 'initial world')
            if mode!='active':
                proof=signature(data,folder)
                if mode=='off':
                    require(proof==signatures[seed], 'watch altered actions')
                signatures[seed]=proof
            events=data['interactions']
            by_id={r['interaction_id']:r for r in events}
            stats=Counter(r['kind'] for r in events)
            invites=Counter(r['actor'] for r in events if r['kind']=='invite')
            def peer_action(actor,ms):
                return next((r for r in data['outcomes'] if r['actor']!=actor and
                             r['start_ms']<=ms<r['sim_ms']), None)
            if mode=='active':
                # Losing the two-actor tie-break is different from deciding to wait.
                for who in ('Bear', 'Rabbit'):
                    checks = [d for d in data['decisions'] if d['actor']==who and d['kind']=='invite']
                    eligible = [d for d in checks if d['sample'] is not None]
                    passed = sum(d['sample']['passed'] for d in eligible)
                    require(len(eligible)==sum(d['gate']=='eligible' for d in checks)
                            and sum(d['selected']=='invite' for d in eligible)==invites[who], 'invitation counts')
                    invitation_checks.append(dict(seed=seed, actor=who, checked=len(checks),
                        blocked=len(checks)-len(eligible), eligible=len(eligible), did_not_pass=len(eligible)-passed,
                        passed_but_peer_won=passed-invites[who], invited=invites[who]))
                for r in data['interests']:
                    mid = r['start_ms']+r['held_ms']//2
                    act = peer_action(r['actor'], mid)
                    require(act and act['action']!='play_together','individual sight')
                    evidence.append(dict(seed=seed,**r,midpoint_segment=act['segment_id'],midpoint_action=act['action']))
                for who in ('Bear','Rabbit'):
                    profile=next(r for r in reversed(data['decisions']) if r['actor']==who)
                    for topic in ('pond','stump','hop'):
                        b=profile['view']['peer_interests'][topic]
                        final.append(dict(seed=seed,actor=who,last_decision_ms=profile['sim_ms'],topic=topic,**b))
            matches = [r for r in data['observations'] if r['kind']=='interest_match']
            for r in matches:
                m=r['memory']
                e=by_id[m['event_id']]
                b=m['belief']
                require(mode=='active' and e['target']==r['actor'], 'owner of interpretation')
                explanations.append(dict(seed=seed,seq=r['seq'],ms=r['sim_ms'],observer=r['actor'],
                    event=m['event_id'],fact=m['outcome'],topic=b['topic'],weight=b['interest'],guess=b['guess'],
                    actual_reason=e['reason']))
            offers=defaultdict(list)
            for d in data['decisions']:
                if d['kind']=='invite' and d['sample'] and mode!='off':
                    offers[d['sim_ms']].append(d)
            changed = skipped = swapped = adjusted = 0
            for ms,rows in offers.items():
                def winner(before):
                    def margin(r):
                        p = r['timing']['before'] if before else r['sample']['probability']
                        return p-r['sample']['roll']
                    leaders = sorted(rows,key=margin,reverse=True)
                    if len(leaders)>1:
                        require(abs(margin(leaders[0])-margin(leaders[1]))>1e-7, 'check near tie manually')
                    return leaders[0]['actor'] if margin(leaders[0])>0 else 'none'
                old, new = winner(True),winner(False)
                for d in rows:
                    require(d['timing']['winner_before']==(old==d['actor']) and
                            (d['selected']=='invite')==(new==d['actor']), 'same draw arbitration')
                if old!=new:
                    changed+=1
                    if new=='none': skipped+=1
                    else: swapped+=1
                for d in rows:
                    if d['timing']['before'] == d['sample']['probability']: continue
                    adjusted+=1
                    peer=peer_action(d['actor'],ms-1)
                    profile=d['view']['peer_interests']
                    t=profile['current']
                    timing.append(dict(seed=seed,ms=ms,seq=d['seq'],decision=d['decision_id'],actor=d['actor'],
                          topic=t,estimate=profile[t]['estimate'],confidence=profile[t]['confidence'],
                          before=d['timing']['before'],after=d['sample']['probability'],roll=d['sample']['roll'],
                          winner_before=old,winner_after=new,selected=d['selected'],peer_action=peer['action'],
                          peer_segment=peer['segment_id']))
            require(mode=='active' or (not adjusted and not changed), 'observation-only mode')
            runs.append(dict(mode=mode,seed=seed,run_id=meta['run_id'],wall_ms=samples[-1]['wall_ms'],
                       replies=total['delivered'],updates=total['interests'],adjusted=adjusted,changed=changed,
                       withheld=skipped,swapped=swapped,interpretations=len(matches),bear_invites=invites['Bear'],
                       rabbit_invites=invites['Rabbit'],accepted=stats['accept'],declined=stats['decline'],
                       unanswered=stats['unanswered'],completed=stats['stay_completed'],
                       end_familiarity=samples[-1]['familiarity'],control_digest=signatures.get(seed,'')))
            print(mode,seed,'validated',changed,'changed',flush=True)
            del data
    out.mkdir(exist_ok=True,parents=True)
    for name, rows in [('runs', runs), ('evidence', evidence), ('timing', timing),
                       ('interpretations', explanations), ('profiles', final),
                       ('invitation-checks', invitation_checks)]:
        csv_out(out/(name+'.csv'),rows)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('root',type=Path)
    p.add_argument('output',type=Path)
    a=p.parse_args()
    report(a.root,a.output)
