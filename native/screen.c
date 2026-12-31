#include "screen.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

static const char *labels[]={"CPU","内存","芯片温度","电量"};
static const uint32_t colors[]={MINT,BLUE,GOLD,LILAC};
static const char *tabs[]={"总览","曲线","进程","系统","面板"};

static int value_of(const Reading *r,int id) {
    switch(id) {
        case 0: return r->cpu;
        case 1: return r->memory;
        case 2: return r->soc;
        default:return r->battery;
    }
}

void push_sample(Screen *ui,Reading r,uint32_t when) {
    ui->value=r;
    ui->now=when;
    ui->points[ui->head]=(Point){r,when};
    ui->head=(ui->head+1)%CAPACITY;
    if (ui->count<CAPACITY) ui->count++;
}
void import_history(Screen *ui,const Control *c,uint32_t now) {
    uint32_t end=__atomic_load_n(&c->written,__ATOMIC_ACQUIRE);
    uint32_t count=end>PP_HISTORY?PP_HISTORY:end;
    for(uint32_t i=count;i>0;i--) {
        Record rec=c->history[(end-i)%PP_HISTORY];
        if (now-rec.at>60000 || (ui->count && (int32_t)(rec.at-ui->now)<=0)) continue;
        Reading r={.cpu=rec.cpu,.memory=rec.memory,.soc=rec.soc,.battery=rec.battery};
        push_sample(ui,r,rec.at);
    }
}
static void format_value(char *buf,int id,int value,int unit) {
    if (value<0) strcpy(buf,"--");
    else if (id==2) snprintf(buf,32,"%d.%d%s",value/10,value%10,unit?"°C":"");
    else snprintf(buf,32,"%d%s",value,unit?"%":"");
}
static void duration(char *buf,int sec) {
    if (sec<0) strcpy(buf,"--");
    else if (sec>=86400) snprintf(buf,32,"%d天 %d时",sec/86400,sec/3600%24);
    else snprintf(buf,32,"%02d:%02d:%02d",sec/3600,sec/60%60,sec%60);
}
static const char *power_state(int status) {
    return status==1?"充电中":status==2?"已充满":status==0?"放电中":status==3?"未充电":"--";
}

static void icon(Surface s,int x,int y,int id,uint32_t c,uint32_t bg) {
    if (id==0) {
        box(s,x-6,y-6,13,13,3,c);
        box(s,x-4,y-4,9,9,1,bg);
        box(s,x-2,y-2,5,5,1,c);
        for(int i=-3;i<=3;i+=3) {
            box(s,x+i,y-8,1,2,0,c);box(s,x+i,y+7,1,2,0,c);
            box(s,x-8,y+i,2,1,0,c);box(s,x+7,y+i,2,1,0,c);
        }
    } else if (id==1) {
        box(s,x-9,y-5,18,11,2,c);
        box(s,x-7,y-3,14,7,1,bg);
        for(int j=-5;j<=5;j+=5) box(s,x+j-1,y-2,3,5,1,c);
        for(int i=-6;i<=6;i+=3) box(s,x+i,y+6,1,2,0,c);
    } else if (id==2) {
        box(s,x-4,y-9,7,14,3,c);dot(s,x-1,y+4,4.8f,c);
        box(s,x-2,y-7,3,12,1,bg);dot(s,x-1,y+4,3,bg);
        line(s,x-1,y-1,x-1,y+4,1.3f,c);dot(s,x-1,y+4,1.7f,c);
        box(s,x+5,y-7,4,1,0,c);box(s,x+5,y-3,3,1,0,c);
    } else {
        box(s,x-9,y-5,17,11,3,c);box(s,x-7,y-3,13,7,1,bg);
        box(s,x-6,y-2,9,5,1,c);box(s,x+9,y-2,2,5,1,c);
    }
}

static void header(Surface s,const Screen *ui) {
    line(s,21,13,15,19,2.2f,WHITE);line(s,15,19,21,25,2.2f,WHITE);
    int xs[]={36,41,45,49,53,56,61},ys[]={20,20,12,27,16,20,20};
    for (int i=1;i<7;i++) line(s,xs[i-1],ys[i-1],xs[i],ys[i],2.1f,MINT);
    text(s,68,19,16,WHITE,"性能监视");
    for(int i=0;i<TAB_COUNT;i++) {
        int x=168+i*54;
        center(s,x,18,16,ui->tab==i?MINT:MUTED,tabs[i]);
        if (ui->tab==i) box(s,x-13,33,26,3,2,MINT);
    }
    int on=ui->options&PP_ON;
    box(s,420,11,1,17,0,TRACK);
    text(s,442,19,14,on?MINT:SOFT,"悬浮窗");
    box(s,498,8,45,23,12,on?MINT:0x354455);
    dot(s,on?531:509,19,8.1f,on?0x09291f:WHITE);
}

static const Point *by_age(const Screen *ui,int i) {
    return &ui->points[(ui->head+CAPACITY-1-i)%CAPACITY];
}
Stats stats(const Screen *ui,int metric,unsigned ms) {
    Stats v={.min=9999,.max=-1,.avg=-1};
    int total=0;
    uint64_t area=0,weight=0;
    for(int i=0;i<ui->count;i++) {
        const Point *p=by_age(ui,i);
        if(ui->now-p->at>ms) break;
        int n=value_of(&p->r,metric);
        if(n<0) continue;
        if(n<v.min) v.min=n;
        if(n>v.max) v.max=n;
        v.count++;
        total+=n;
        // CPU deltas represent the preceding interval. Integrate sensor
        // samples linearly. Do not assign any weight to gaps in collection.
        if (i+1<ui->count) {
            const Point *q=by_age(ui,i+1);
            unsigned dt=p->at-q->at;
            int before=value_of(&q->r,metric);
            if (dt && dt<3200 && (metric==0 || before>=0)) {
                unsigned remain=ms-(ui->now-p->at);
                unsigned span=dt<remain?dt:remain;
                if (metric==0) before=n;
                int edge=n+(before-n)*(int)span/(int)dt;
                area+=(uint64_t)(edge+n)*span;
                weight+=span*2;
            }
        }
    }
    if (weight) v.avg=(int)((area+weight/2)/weight);
    else if (v.count) v.avg=(total+v.count/2)/v.count;
    return v;
}

static void chart(Surface s,const Screen *ui,int id,int x,int y,int w,int h,int big) {
    unsigned span=big?60000:24000;
    Stats a=stats(ui,id,span);
    uint32_t accent=colors[id];
    int lo=0,hi=100;
    if (a.count && id!=0) {
        int pad=id==2?(big?10:25):5;
        lo=a.min-pad;
        hi=a.max+pad;
        if(lo<0) lo=0;
        if (id!=2 && hi>100) hi=100;
    }
    if (big) {
        char t[32];
        format_value(t,id,hi,1);
        right(s,x-8,y+4,12,MUTED,t);
        format_value(t,id,lo,1);
        right(s,x-8,y+h-5,12,MUTED,t);
        for (int k=0;k<3;k++) box(s,x,y+h*k/2,w,1,0,TRACK);
        for (int k=0;k<5;k++) box(s,x+w*k/4,y,1,h,0,0x202e3e);
    } else box(s,x,y+h,w,1,0,TRACK);
    int lx=0,ly=0,valid=0;
    unsigned last=0;
    for(int i=ui->count-1;i>=0;i--) {
        const Point *p=by_age(ui,i);
        unsigned age=ui->now-p->at;
        int n=value_of(&p->r,id);
        if (age>span || n<0) {valid=0;continue;}
        int px=x+w-(int)((age*w+span/2)/span),py=y+h-((n-lo)*h+(hi-lo)/2)/(hi-lo);
        if (valid && last-age<3200 && px>lx) {
            for(int j=lx;j<px;j++) {
                int yy=ly+(py-ly)*(j-lx)/(px-lx);
                for(int k=yy;k<=y+h;k++) alpha_pixel(s,j,k,accent,9+53*(y+h-k)/(y+h-yy+1));
            }
            line(s,lx,ly,px,py,big?2.1f:1.7f,accent);
        }
        if (!valid || !age) dot(s,px,py,age?1:2.7f,accent);
        valid=1; lx=px; ly=py; last=age;
    }
}

static void bar(Surface s,int x,int y,int w,int pct,uint32_t c) {
    box(s,x,y,w,5,2,TRACK);
    if (pct>0) box(s,x,y,(w*pct+99)/100,5,2,c);
}
static void network(Surface s,const Reading *r) {
    char b[32];
    int online=r->wifi_dbm!=-1;
    for (int i=0;i<4;i++)
        box(s,15+i*5,155-i*3,3,4+i*3,1,online && r->wifi_dbm>=-92+10*i?MINT:TRACK);
    if (online) snprintf(b,sizeof b,"%d dBm",r->wifi_dbm);
    else strcpy(b,"-- dBm");
    text(s,42,150,14,SOFT,b);
    for(int i=0;i<2;i++) {
        int x=129+i*134,v=i?-1:1;
        uint32_t c=i?BLUE:MINT;
        line(s,x,150-6*v,x,150+6*v,2,c);
        line(s,x-4,150+2*v,x,150+6*v,2,c);
        line(s,x+4,150+2*v,x,150+6*v,2,c);
        format_rate(b,i?r->up:r->down);
        text(s,x+13,150,14,WHITE,b);
    }
    duration(b,r->uptime);
    text(s,404,150,14,MUTED,"已运行");
    right(s,545,150,14,WHITE,b);
}

static void overview(Surface s,const Screen *ui) {
    char b[32];
    const Reading *r=&ui->value;
    for (int i=0;i<4;i++) {
        int x=10+137*i;
        uint32_t accent=colors[i];
        int v=value_of(r,i);
        box(s,x,43,129,89,12,CARD);
        icon(s,x+20,59,i,accent,CARD);
        text(s,x+37,59,14,SOFT,labels[i]);
        format_value(b,i,v,0);
        text(s,x+12,86,28,WHITE,b);
        text(s,x+15+width(28,b),90,16,accent,i==2?"°C":"%");
        if (i==0 && ui->sensors.mhz>0) {
            snprintf(b,sizeof b,"%s%d MHz",ui->sensors.estimated?"约 ":"",ui->sensors.mhz);
            text(s,x+13,115,14,MINT,b);
        } else if (i==0 || i==2) chart(s,ui,i,x+13,105,102,16,0);
        else {
            bar(s,x+13,104,103,v,accent);
            if (i==1 && r->memory>=0)
                snprintf(b,sizeof b,"%d / %d MiB",(r->ram_total-r->ram_available+512)/1024,(r->ram_total+512)/1024);
            else if (i==3 && r->voltage_mv>0)
                snprintf(b,sizeof b,"%.2f V",r->voltage_mv/1000.0);
            else strcpy(b,"--");
            text(s,x+13,119,12,MUTED,b);
            if (i==3) right(s,x+116,119,12,MUTED,power_state(r->charging));
        }
    }
    network(s,r);
}

static void history(Surface s,const Screen *ui) {
    char b[32];
    for (int i=0;i<4;i++) {
        int y=42+i*31;
        uint32_t c=colors[i];
        if (ui->metric==i) box(s,10,y,143,29,8,mix(BG,c,40));
        dot(s,22,y+14,3.4f,c);
        text(s,33,y+14,14,ui->metric==i?WHITE:MUTED,labels[i]);
        format_value(b,i,value_of(&ui->value,i),1);
        right(s,145,y+14,14,c,b);
    }
    int id=ui->metric;
    Stats a=stats(ui,id,60000);
    box(s,161,42,389,122,12,CARD);
    text(s,175,59,14,WHITE,"最近 60 秒");
    text(s,310,59,12,MUTED,"均值");
    format_value(b,id,a.avg,1);
    text(s,344,59,14,WHITE,b);
    text(s,435,59,12,MUTED,"峰值");
    format_value(b,id,a.max,1);
    text(s,469,59,14,colors[id],b);
    chart(s,ui,id,231,79,300,57,1);
    text(s,231,151,12,MUTED,"-60s");
    center(s,381,151,12,MUTED,"-30s");
    right(s,535,151,12,MUTED,"现在");
}

static const char *state_text(char state) {
    switch(state) {
        case 'R':return "运行";
        case 'S':return "睡眠";
        case 'D':return "等待";
        case 'I':return "空闲";
        case 'Z':return "僵尸";
        case 'T':case 't':return "暂停";
        default:return "--";
    }
}
int scroll_at(Screen *ui,int rows,int position) {
    int max=ui->procs.n>TOP_N?ui->procs.n-TOP_N:0;
    if (ui->tab==PROCESSES) {
        int old=ui->offset;
        int n=old+rows;
        if (position>=0) n=((position-72)*max+44)/88;
        ui->offset=n<0?0:n>max?max:n;
        return old!=ui->offset;
    }
    if (ui->tab==SYSTEM_PAGE && rows) {
        int n=ui->section+(rows>0?1:-1);
        if (n<0 || n>2) return 0;
        ui->section=n;
        return 1;
    }
    return 0;
}
static void process_view(Surface s,const Screen *ui) {
    const ProcessList *procs=&ui->procs;
    char b[48];
    box(s,8,42,544,123,12,CARD);
    int last=ui->offset+TOP_N;
    if (last>procs->n) last=procs->n;
    snprintf(b,sizeof b,"%s %d-%d/%d",ui->offset?"回顶部":"实时",
            procs->n?ui->offset+1:0,last,procs->n);
    text(s,18,56,12,ui->offset?GOLD:SOFT,b);
    right(s,201,56,12,MUTED,"PID");
    center(s,234,56,12,MUTED,"状态");
    right(s,293,56,12,MUTED,"线程");
    for(int k=0;k<2;k++) {
        int x=305+k*115;
        uint32_t c=k?BLUE:MINT;
        int active=ui->by_memory==k;
        box(s,x,44,109,24,7,active?mix(CARD,c,39):TRACK);
        center(s,x+49,56,14,active?c:SOFT,k?"内存 RSS":"CPU 占用");
        if(active) {
            line(s,x+90,54,x+94,58,1.8f,c);
            line(s,x+94,58,x+98,54,1.8f,c);
        }
    }
    if (!procs->n) center(s,280,111,14,MUTED,"暂时无法读取进程");
    for(int i=0;i+ui->offset<last;i++) {
        int y=81+23*i;
        const Process *p=&procs->items[ui->offset+i];
        if(i&1) box(s,13,y-11,520,22,4,0x192532);
        snprintf(b,sizeof b,"%.23s",p->name);
        int n=(int)strlen(b);
        if(width(14,b)>138) {
            while(n>1 && width(14,b)>126) b[--n]=0;
            strcat(b,"...");
        }
        text(s,18,y,14,WHITE,b);
        snprintf(b,sizeof b,"%u",p->pid);
        right(s,201,y,12,SOFT,b);
        center(s,234,y,12,p->state=='R'?MINT:MUTED,state_text(p->state));
        snprintf(b,sizeof b,"%u",p->threads);
        right(s,293,y,12,SOFT,b);
        if(p->cpu>=0) snprintf(b,sizeof b,"%d%%",p->cpu);
        else strcpy(b,"--");
        bar(s,313,y-2,49,p->cpu,MINT);
        right(s,406,y,14,MINT,b);
        if (p->rss_kib>=1024) snprintf(b,sizeof b,"%.1f MiB",p->rss_kib/1024.0);
        else snprintf(b,sizeof b,"%u KiB",p->rss_kib);
        right(s,520,y,14,BLUE,b);
    }
    if (procs->n>TOP_N) {
        int h=92*TOP_N/procs->n;
        if (h<10) h=10;
        box(s,539,69,5,92,2,TRACK);
        box(s,539,69+(92-h)*ui->offset/(procs->n-TOP_N),5,h,2,ui->offset?GOLD:MINT);
    }
}

static void info(Surface s,int col,int row,const char *key,const char *val,uint32_t c) {
    int x=col?325:93,y=59+29*row;
    text(s,x+10,y,14,MUTED,key);
    right(s,x+214,y,14,c,val);
    if (row<3) box(s,x+10,y+15,204,1,0,0x223041);
}
static void quantity(char *buf,int value,const char *suffix) {
    if (value<0) strcpy(buf,"--");
    else snprintf(buf,48,"%d%s",value,suffix);
}
static void system_view(Surface s,const Screen *ui) {
    const Reading *r=&ui->value;
    const Sensors *v=&ui->sensors;
    char b[64];
    const char *sections[]={"性能","电池","设备"};
    for (int i=0;i<3;i++) {
        int active=ui->section==i;
        box(s,10,42+i*42,76,38,9,active?0x174338:CARD);
        center(s,48,61+i*42,16,active?MINT:SOFT,sections[i]);
    }
    box(s,93,42,225,122,12,CARD);box(s,325,42,225,122,12,CARD);
    if (ui->section==0) {
        quantity(b,v->mhz," MHz");
        info(s,0,0,v->estimated?"CPU 估频":"CPU 频率",b,MINT);
        if (v->load100>=0) snprintf(b,sizeof b,"%.2f",v->load100/100.);
        else strcpy(b,"--");
        info(s,0,1,"1 分钟负载",b,WHITE);
        if (v->tasks>0) snprintf(b,sizeof b,"%d / %d",v->runnable,v->tasks);
        else strcpy(b,"--");
        info(s,0,2,"可运行 / 总任务",b,WHITE);
        quantity(b,v->brightness,"%");
        info(s,0,3,"屏幕亮度",b,GOLD);
        if (r->ram_available>=0) snprintf(b,sizeof b,"%.1f MiB",r->ram_available/1024.);
        else strcpy(b,"--");
        info(s,1,0,"可用内存",b,BLUE);
        if (v->cached_kib>=0) snprintf(b,sizeof b,"%.1f MiB",v->cached_kib/1024.);
        else strcpy(b,"--");
        info(s,1,1,"文件缓存",b,WHITE);
        format_rate(b,v->read_bps);info(s,1,2,"存储读取",b,MINT);
        format_rate(b,v->write_bps);info(s,1,3,"存储写入",b,BLUE);
    } else if (ui->section==1) {
        int external=v->online==1 || r->charging==1;
        int model=v->source==POWER_MODEL;
        int estimate=model || v->source==POWER_RUNTIME || v->source==POWER_DROP;
        quantity(b,v->mw," mW");
        info(s,0,0,model?"动态估算功耗":estimate?"估算功耗":"放电功率",external?"外接供电":b,MINT);
        quantity(b,v->ma," mA");
        info(s,0,1,estimate?"估算电流":"放电电流",b,WHITE);
        if(v->empty_sec>0 && v->empty_sec<604800)
            snprintf(b,sizeof b,"%d时 %02d分",v->empty_sec/3600,v->empty_sec/60%60);
        else strcpy(b,"--");
        info(s,0,2,"预计续航",b,WHITE);
        const char *src=external?"拔电后查看":v->source==POWER_DROP?"最近 1% 电量":
            v->source==POWER_RUNTIME?"剩余续航推算":v->source==POWER_NONE?"暂无数据":"电池传感器";
        if (model) {
            quantity(b,v->average_mw," mW");
            info(s,0,3,v->from_drop?"近 1% 估算均值":"续航推算均值",b,GOLD);
        } else info(s,0,3,"功率依据",src,GOLD);
        quantity(b,r->battery,"%");
        info(s,1,0,power_state(r->charging),b,LILAC);
        quantity(b,r->voltage_mv," mV");info(s,1,1,"电池电压",b,WHITE);
        quantity(b,r->battery_temp<0?-1:r->battery_temp/10,"°C");info(s,1,2,"电池温度",b,GOLD);
        quantity(b,v->capacity_mah," mAh");info(s,1,3,"设计容量",b,WHITE);
    } else {
        info(s,0,0,"设备","有道词典笔 S6 Pro",MINT);
        info(s,0,1,"芯片","CV1826 · A53 单核",WHITE);
        info(s,0,2,"系统","Linux 4.19 · ARMv7",WHITE);
        info(s,0,3,"屏幕","560 × 170",WHITE);
        if (r->ram_total>0) snprintf(b,sizeof b,"%.1f MiB",r->ram_total/1024.);
        else strcpy(b,"--");
        info(s,1,0,"总内存",b,BLUE);
        if (r->free_mib>=0) snprintf(b,sizeof b,"%.2f / %.2f GiB",r->free_mib/1024.,r->disk_mib/1024.);
        else strcpy(b,"--");
        info(s,1,1,"可用存储",b,WHITE);
        duration(b,r->uptime);info(s,1,2,"开机时长",b,WHITE);
        format_value(b,2,r->soc,1);info(s,1,3,"芯片温度",b,GOLD);
    }
}

static void choice(Surface s,int x,int y,int w,const char *name,int active) {
    box(s,x,y,w,28,7,active?0x174338:CARD);
    center(s,x+w/2,y+14,14,active?MINT:SOFT,name);
}
static void preferences(Surface s,const Screen *ui) {
    unsigned opts=ui->options;
    int detail=opts&PP_DETAIL;
    box(s,10,43,245,120,12,CARD);
    text(s,23,60,14,WHITE,ui->position?"自定义位置":"悬浮窗预览");
    right(s,242,60,12,opts&PP_ON?MINT:MUTED,opts&PP_ON?"已开启":"已关闭");
    panel(s,132-panel_width(detail)/2,98-panel_height(detail)/2,&ui->value,detail);
    int drag=!!(opts&PP_DRAG);
    box(s,16,127,87,32,9,drag?0x174338:TRACK);
    dot(s,27,143,3.5f,drag?MINT:MUTED);
    text(s,36,143,14,drag?MINT:SOFT,"长按拖动");
    if (opts&PP_ON) {
        box(s,108,127,139,32,9,0x174338);
        center(s,177,143,14,MINT,"返回桌面查看");
    } else {
        center(s,177,143,12,ui->error?BAD:SOFT,ui->error?"启动失败，请重试":"点右上角开启");
    }
    text(s,272,56,14,MUTED,"位置");
    text(s,272,88,14,MUTED,"样式");
    text(s,272,120,14,MUTED,"刷新");
    text(s,272,152,14,MUTED,"滑动");
    const char *corners[]={"左上","右上","左下","右下"};
    for (unsigned i=0;i<4;i++) choice(s,315+60*i,42,55,corners[i],!ui->position && PP_CORNER(opts)==i);
    choice(s,315,74,115,"精简",!detail);
    choice(s,435,74,115,"详细",detail);
    choice(s,315,106,115,"1 秒",!(opts&PP_SLOW));
    choice(s,435,106,115,"2 秒",opts&PP_SLOW);
    choice(s,315,138,115,"自动收起",!(opts&PP_ALWAYS));
    choice(s,435,138,115,"保持显示",opts&PP_ALWAYS);
}

void draw_screen(Surface s,const Screen *ui) {
    box(s,0,0,W,H,0,BG);
    header(s,ui);
    switch(ui->tab) {
        case OVERVIEW: overview(s,ui);break;
        case HISTORY: history(s,ui);break;
        case PROCESSES: process_view(s,ui);break;
        case SYSTEM_PAGE: system_view(s,ui);break;
        case PREFERENCES: preferences(s,ui);break;
    }
}
int tap_at(Screen *ui,int x,int y) {
    if ((unsigned)x>=W || (unsigned)y>=H) return NO_ACTION;
    if (y<40) {
        if (x<39) {
            if (!ui->tab) return LEAVE;
            ui->tab=0;
        } else if (x<141) ui->tab=OVERVIEW;
        else if (x<411) ui->tab=(x-141)/54;
        else if (x>=428) {ui->options^=PP_ON;ui->error=0;ui->tab=PREFERENCES;return TOGGLE;}
    } else if (ui->tab==0 && y<133) {
        ui->metric=(x-6)/137;
        if (ui->metric>3) ui->metric=3;
        ui->tab=1;
    } else if (ui->tab==1 && x<158 && y<165) {
        ui->metric=(y-41)/31;
    } else if (ui->tab==PROCESSES && y<69) {
        if (x>=305) ui->by_memory=x>=417;
        if (x>=305 || x<160) ui->offset=0;
    } else if (ui->tab==PROCESSES && x>=521) {
        scroll_at(ui,0,y);
    } else if (ui->tab==SYSTEM_PAGE && x<90 && y>=42 && y<166) {
        ui->section=(y-42)/42;
    } else if (ui->tab==PREFERENCES && x>=10 && x<106 && y>=125) {
        ui->options^=PP_DRAG;
        return CHANGE_OPTIONS;
    } else if (ui->tab==PREFERENCES && x>=106 && x<255 && y>=125 && (ui->options&PP_ON)) {
        return LEAVE;
    } else if (ui->tab==PREFERENCES && x>=312 && x<554 && y<168) {
        if (y<72) {
            ui->position=0;
            ui->options=(ui->options&~PP_POS(3))|PP_POS((x-313)/60>3?3:(x-313)/60);
        }
        else {
            unsigned bit=y<104?PP_DETAIL:y<136?PP_SLOW:PP_ALWAYS;
            if (x<433) ui->options&=~bit;
            else ui->options|=bit;
        }
        return CHANGE_OPTIONS;
    }
    return NO_ACTION;
}
