import csv, sys
from datetime import datetime, timezone, timedelta
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt, matplotlib.dates as md
pst=timezone(timedelta(hours=-8))
rows=list(csv.DictReader(open(sys.argv[1])))
def ts(s): return datetime.fromisoformat(s[:-3]+'+00:00' if s.endswith('+00') else s).astimezone(pst)
t=[ts(r['received_at']) for r in rows]; temp=[float(r['temp_c']) for r in rows]
start=datetime(2026,12,2,21,tzinfo=pst); hours=[start+timedelta(hours=i) for i in range(72)]
counts=[sum(1 for x in t if h<=x<h+timedelta(hours=1)) for h in hours]
print(min(counts), [ (h.strftime('%m-%d %H'),c) for h,c in zip(hours,counts) if c<59])
blue='#257de0'; ink='#191919'; ink2='#666666'; grid='#e6e6e6'
plt.rcParams.update({'font.family':'DejaVu Sans','font.size':9,'axes.edgecolor':ink2,'axes.labelcolor':ink,'xtick.color':ink2,'ytick.color':ink2})
fig,(a,b)=plt.subplots(2,1,figsize=(7,4.4),sharex=True,gridspec_kw={'height_ratios':[1,1],'hspace':0.35})
a.bar([h+timedelta(minutes=30) for h in hours],counts,width=1/24*0.85,color=blue,linewidth=0)
a.axhline(60,color=ink2,lw=1,ls=(0,(3,3)))
a.text(hours[-1]+timedelta(hours=1),62.5,'expected: 60 per hour',color=ink2,fontsize=8,ha='right')
a.set_ylim(0,72); a.set_ylabel('Heartbeats\nreceived / hour')
i=max(range(72),key=lambda k:-counts[k]); 
a.annotate(f'Server outage\n(disk full) {counts[i]}/60',xy=(hours[i]+timedelta(minutes=30),counts[i]),xytext=(hours[i]+timedelta(hours=5),22),fontsize=8,color=ink,bbox=dict(boxstyle='round,pad=0.35',fc='white',ec=ink2,lw=0.6),arrowprops=dict(arrowstyle='-',color=ink2,lw=0.8))
b.plot(t,temp,color=blue,lw=1.6)
b.set_ylabel('Box temperature\n(°C)'); b.set_ylim(16,28)
for ax in (a,b):
    ax.grid(axis='y',color=grid,lw=0.8); ax.set_axisbelow(True)
    for s in ('top','right'): ax.spines[s].set_visible(False)
b.xaxis.set_major_locator(md.HourLocator(byhour=[0,12],tz=pst)); b.xaxis.set_major_formatter(md.DateFormatter('%b %d\n%H:%M',tz=pst))
b.set_xlim(hours[0],hours[-1]+timedelta(hours=1))
fig.savefig(sys.argv[2],bbox_inches='tight',dpi=300)
