/*
 * 自主月結時間帳戶制試算器 v2 - 純 C11 單檔版
 * No third-party libraries. Data: time_account_data.json beside the program.
 * This is a planning/simulation tool, not a legal compliance determination.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define APP_VERSION 2
#define MAX_ITEMS 1024
#define SDATE 11
#define STIME 6
#define SID 20
#define STEXT 192
#define SPATH 1024

typedef struct { char id[SID], date[SDATE], name[STEXT]; } Holiday;
typedef struct { char id[SID], date[SDATE], start[STIME], end[STIME], note[STEXT]; int actual, basic, overtime; } Work;
typedef struct { char id[SID], date[SDATE], type[64], pay[64]; int actual, rounded, credit; } Leave;
typedef struct { char id[SID], date[SDATE], start[STIME], end[STIME], notice[SDATE], reason[STEXT]; } Mandatory;
typedef struct { char id[SID], date[SDATE], settlement[16], note[STEXT]; int minutes, used; } Overtime;
typedef struct { char id[SID], date[SDATE], note[STEXT], source[SID], authorization[SID]; int minutes; } Comp;
typedef struct { char id[SID], start[32], end[32], note[STEXT]; int units; } Rest;
typedef struct { char id[SID], month[8], closed_at[32]; int required, basic, leave_credit, remaining, overtime, rest_entitlement, rest_used, quarterly; } Closure;
typedef struct {
    Holiday holidays[MAX_ITEMS]; size_t nh;
    Work works[MAX_ITEMS]; size_t nw;
    Leave leaves[MAX_ITEMS]; size_t nl;
    Mandatory mandatory[MAX_ITEMS]; size_t nm;
    Overtime auth[MAX_ITEMS]; size_t na;
    Comp comp[MAX_ITEMS]; size_t nc;
    Rest rests[MAX_ITEMS]; size_t nr;
    Closure closures[MAX_ITEMS]; size_t ncl;
} AppData;
typedef struct { int required, basic, leave_credit, remaining, overtime, rest_entitlement, rest_used; } Totals;

static AppData g;
static char data_path[SPATH], error_path[SPATH];
static unsigned long id_counter = 0;

static void trim_newline(char *s) { size_t n = strlen(s); while (n && (s[n-1]=='\n'||s[n-1]=='\r')) s[--n]='\0'; }
static void copy_s(char *dst, size_t cap, const char *src) {
    size_t n;
    if (!cap) return;
    if (!src) src = "";
    n = strlen(src);
    if (n >= cap) n = cap - 1;
    memmove(dst, src, n);
    dst[n] = '\0';
}
static void now_s(char *out, size_t cap) { time_t t=time(NULL); struct tm *p=localtime(&t); if(p) strftime(out,cap,"%Y-%m-%d %H:%M:%S",p); else copy_s(out,cap,"unknown"); }
static void make_id(char out[SID]) { unsigned long long v=((unsigned long long)time(NULL)<<20) ^ ((unsigned long long)clock()<<4) ^ ++id_counter; snprintf(out,SID,"%012llx",v & 0xffffffffffffULL); }
static void rule(char c) { int i; for(i=0;i<72;i++) putchar(c); putchar('\n'); }
static void pause_enter(void) { char b[8]; printf("\n按 Enter 繼續..."); fflush(stdout); if(!fgets(b,sizeof b,stdin)) clearerr(stdin); }

static int read_line(const char *prompt, char *out, size_t cap, int blank_ok) {
    for (;;) { printf("%s",prompt); fflush(stdout); if(!fgets(out,(int)cap,stdin)) return 0; trim_newline(out); if(blank_ok||out[0]) return 1; puts("不可空白，請重新輸入。"); }
}
static int input_int(const char *prompt, int min, int max) {
    char b[64], *e; long v;
    for (;;) { if(!read_line(prompt,b,sizeof b,0)) return min; errno=0; v=strtol(b,&e,10); if(!errno&&*e=='\0'&&v>=min&&v<=max) return (int)v; puts("輸入不是有效範圍內的整數。"); }
}
static int choice(const char *prompt, int min, int max) { return input_int(prompt,min,max); }

static int leap(int y) { return y%4==0 && (y%100!=0 || y%400==0); }
static int dim(int y,int m) { static const int d[]={0,31,28,31,30,31,30,31,31,30,31,30,31}; return m==2?d[m]+leap(y):d[m]; }
static int valid_date(int y,int m,int d) { return y>=1&&y<=9999&&m>=1&&m<=12&&d>=1&&d<=dim(y,m); }
static int parse_date(const char *s,int *y,int *m,int *d) { char x; return sscanf(s,"%4d-%2d-%2d%c",y,m,d,&x)==3 && valid_date(*y,*m,*d); }
static int parse_month(const char *s,int *y,int *m) { char x; return sscanf(s,"%4d-%2d%c",y,m,&x)==2 && *y>=1&&*y<=9999&&*m>=1&&*m<=12; }
static int parse_hm(const char *s,int *h,int *m) { char x; return sscanf(s,"%2d:%2d%c",h,m,&x)==2&&*h>=0&&*h<24&&*m>=0&&*m<60; }
static int weekday(int y,int m,int d) { /* Zeller: 0=Sat, 1=Sun, ... 6=Fri */ if(m<3){m+=12;y--;} return (d+13*(m+1)/5+y+y/4-y/100+y/400)%7; }
static int weekends(int y,int m) { int d,n=0; for(d=1;d<=dim(y,m);d++){int w=weekday(y,m,d); if(w==0||w==1)n++;} return n; }
static int same_month(const char *date,int y,int m) { char k[32]; snprintf(k,sizeof k,"%04d-%02d",y,m); return strncmp(date,k,7)==0; }
static void fmt_minutes(int n,char out[32]) { snprintf(out,32,"%s%d:%02d",n<0?"-":"",abs(n)/60,abs(n)%60); }
static int month_closed(int y,int m) { size_t i; for(i=0;i<g.ncl;i++) if(same_month(g.closures[i].month,y,m)) return 1; return 0; }
static int ensure_open(int y,int m) { if(month_closed(y,m)){printf("%04d-%02d 已關帳，不可修改。\n",y,m);return 0;} return 1; }

static int input_date_value(const char *prompt,char out[SDATE],int *y,int *m,int *d) {
    for(;;){ if(!read_line(prompt,out,SDATE,0))return 0; if(parse_date(out,y,m,d))return 1; puts("日期格式必須是 YYYY-MM-DD，例如 2026-08-15。"); }
}
static int input_month_value(int *y,int *m) { char b[16]; for(;;){if(!read_line("月份（YYYY-MM）：",b,sizeof b,0))return 0;if(parse_month(b,y,m))return 1;puts("月份格式必須是 YYYY-MM，例如 2026-08。");} }
static int input_time_value(const char *prompt,char out[STIME],int *minutes) { int h,m; for(;;){if(!read_line(prompt,out,STIME,0))return 0;if(parse_hm(out,&h,&m)){*minutes=h*60+m;return 1;}puts("時間格式必須是 HH:MM，例如 09:30。");} }

/* ---------- Minimal JSON reader/writer for this fixed schema ---------- */
static char *read_all(const char *path,size_t *len) {
    FILE *f=fopen(path,"rb"); long n; char *b; if(!f)return NULL; if(fseek(f,0,SEEK_END)||((n=ftell(f))<0)||fseek(f,0,SEEK_SET)){fclose(f);return NULL;}
    b=(char*)malloc((size_t)n+1); if(!b){fclose(f);return NULL;} *len=fread(b,1,(size_t)n,f); b[*len]='\0'; fclose(f); return b;
}
static const char *skip_ws(const char *p){while(*p&&isspace((unsigned char)*p))p++;return p;}
static const char *find_key(const char *obj,const char *key){char q[96];snprintf(q,sizeof q,"\"%s\"",key);return strstr(obj,q);}
static int json_string_at(const char *p,char *out,size_t cap){size_t n=0;p=skip_ws(p);if(*p!='\"')return 0;p++;while(*p&&*p!='\"'){unsigned char c=(unsigned char)*p++;if(c=='\\'){c=(unsigned char)*p++;switch(c){case'n':c='\n';break;case'r':c='\r';break;case't':c='\t';break;case'b':c='\b';break;case'f':c='\f';break;case'u':{unsigned v=0;int i;for(i=0;i<4&&isxdigit((unsigned char)p[i]);i++){v=v*16+(unsigned)(isdigit((unsigned char)p[i])?p[i]-'0':tolower((unsigned char)p[i])-'a'+10);}if(i==4){p+=4;if(v<128)c=(unsigned char)v;else c='?';}break;}default:break;}}if(n+1<cap)out[n++]=(char)c;}if(cap)out[n]='\0';return *p=='\"';}
static int jstr(const char *obj,const char *key,char *out,size_t cap){const char *p=find_key(obj,key);if(!p)return 0;p=strchr(p,':');return p&&json_string_at(p+1,out,cap);}
static int jint(const char *obj,const char *key,int def){const char *p=find_key(obj,key);char *e;long v;if(!p)return def;p=strchr(p,':');if(!p)return def;v=strtol(skip_ws(p+1),&e,10);return e==skip_ws(p+1)?def:(int)v;}
static int jbool(const char *obj,const char *key,int def){const char *p=find_key(obj,key);if(!p)return def;p=strchr(p,':');if(!p)return def;p=skip_ws(p+1);return !strncmp(p,"true",4)?1:(!strncmp(p,"false",5)?0:def);}
static int array_region(const char *json,const char *key,const char **a,const char **z){const char *p=find_key(json,key),*q;int depth=0,str=0,esc=0;if(!p||(p=strchr(p,'['))==NULL)return 0;for(q=p;*q;q++){if(str){if(esc)esc=0;else if(*q=='\\')esc=1;else if(*q=='\"')str=0;}else{if(*q=='\"')str=1;else if(*q=='[')depth++;else if(*q==']'&&!--depth){*a=p+1;*z=q;return 1;}}}return 0;}
static const char *next_object(const char *p,const char *z,char **obj){const char *s,*q;int depth=0,str=0,esc=0;size_t n;while(p<z&&*p!='{')p++;if(p>=z)return NULL;s=p;for(q=p;q<z;q++){if(str){if(esc)esc=0;else if(*q=='\\')esc=1;else if(*q=='\"')str=0;}else{if(*q=='\"')str=1;else if(*q=='{')depth++;else if(*q=='}'&&!--depth){n=(size_t)(q-s+1);*obj=(char*)malloc(n+1);if(!*obj)return NULL;memcpy(*obj,s,n);(*obj)[n]='\0';return q+1;}}}return NULL;}
static void jesc(FILE *f,const char *s){fputc('\"',f);for(;*s;s++){unsigned char c=(unsigned char)*s;if(c=='\"'||c=='\\'){fputc('\\',f);fputc(c,f);}else if(c=='\n')fputs("\\n",f);else if(c=='\r')fputs("\\r",f);else if(c=='\t')fputs("\\t",f);else if(c>=32)fputc(c,f);}fputc('\"',f);}
static void keystr(FILE*f,const char*k,const char*v,int comma){fprintf(f,"      \"%s\": ",k);jesc(f,v);fprintf(f,"%s\n",comma?",":"");}
static void keyint(FILE*f,const char*k,int v,int comma){fprintf(f,"      \"%s\": %d%s\n",k,v,comma?",":"");}
static void keybool(FILE*f,const char*k,int v,int comma){fprintf(f,"      \"%s\": %s%s\n",k,v?"true":"false",comma?",":"");}

static void load_objects(const char *json,const char *key,int kind){
    const char *p,*z;char *o;if(!array_region(json,key,&p,&z))return;
    while((p=next_object(p,z,&o))!=NULL){
        if(kind==1&&g.nh<MAX_ITEMS){Holiday*x=&g.holidays[g.nh++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"date",x->date,sizeof x->date);jstr(o,"name",x->name,sizeof x->name);}
        else if(kind==2&&g.nw<MAX_ITEMS){Work*x=&g.works[g.nw++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"date",x->date,sizeof x->date);jstr(o,"start",x->start,sizeof x->start);jstr(o,"end",x->end,sizeof x->end);jstr(o,"note",x->note,sizeof x->note);x->actual=jint(o,"actual_minutes",0);x->basic=jint(o,"basic_minutes",0);x->overtime=jint(o,"overtime_minutes",0);}
        else if(kind==3&&g.nl<MAX_ITEMS){Leave*x=&g.leaves[g.nl++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"date",x->date,sizeof x->date);jstr(o,"type",x->type,sizeof x->type);jstr(o,"pay_effect",x->pay,sizeof x->pay);x->actual=jint(o,"actual_minutes",0);x->rounded=jint(o,"rounded_minutes",0);x->credit=jbool(o,"work_credit",0);}
        else if(kind==4&&g.nm<MAX_ITEMS){Mandatory*x=&g.mandatory[g.nm++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"date",x->date,sizeof x->date);jstr(o,"start",x->start,sizeof x->start);jstr(o,"end",x->end,sizeof x->end);jstr(o,"notice_date",x->notice,sizeof x->notice);jstr(o,"reason",x->reason,sizeof x->reason);}
        else if(kind==5&&g.na<MAX_ITEMS){Overtime*x=&g.auth[g.na++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"date",x->date,sizeof x->date);jstr(o,"settlement",x->settlement,sizeof x->settlement);jstr(o,"note",x->note,sizeof x->note);x->minutes=jint(o,"minutes",0);x->used=jint(o,"used_minutes",0);}
        else if(kind==6&&g.nc<MAX_ITEMS){Comp*x=&g.comp[g.nc++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"date",x->date,sizeof x->date);jstr(o,"note",x->note,sizeof x->note);jstr(o,"source_work_id",x->source,sizeof x->source);jstr(o,"authorization_id",x->authorization,sizeof x->authorization);x->minutes=jint(o,"minutes",0);}
        else if(kind==7&&g.nr<MAX_ITEMS){Rest*x=&g.rests[g.nr++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"start",x->start,sizeof x->start);jstr(o,"end",x->end,sizeof x->end);jstr(o,"note",x->note,sizeof x->note);x->units=jint(o,"units",1);}
        else if(kind==8&&g.ncl<MAX_ITEMS){Closure*x=&g.closures[g.ncl++];memset(x,0,sizeof*x);jstr(o,"id",x->id,sizeof x->id);jstr(o,"month",x->month,sizeof x->month);jstr(o,"closed_at",x->closed_at,sizeof x->closed_at);x->quarterly=jbool(o,"quarterly_review_flag",0);x->required=jint(o,"required",0);x->basic=jint(o,"basic_work",0);x->leave_credit=jint(o,"leave_credit",0);x->remaining=jint(o,"remaining",0);x->overtime=jint(o,"overtime",0);x->rest_entitlement=jint(o,"rest_entitlement",0);x->rest_used=jint(o,"rest_used",0);}
        free(o);
    }
}
static void broken_backup(void){char b[SPATH+64],stamp[32];time_t t=time(NULL);struct tm*p=localtime(&t);if(p)strftime(stamp,sizeof stamp,"%Y%m%d_%H%M%S",p);else copy_s(stamp,sizeof stamp,"unknown");snprintf(b,sizeof b,"%s.broken_%s.json",data_path,stamp);rename(data_path,b);fprintf(stderr,"資料檔損壞，原檔已嘗試保留為：%s\n",b);}
static int load_data(void){size_t n=0;char*j;memset(&g,0,sizeof g);j=read_all(data_path,&n);if(!j){return errno==ENOENT?1:0;}if(n<2||*skip_ws(j)!='{'){free(j);broken_backup();return 1;}load_objects(j,"holidays",1);load_objects(j,"work_records",2);load_objects(j,"leaves",3);load_objects(j,"mandatory_attendance",4);load_objects(j,"overtime_authorizations",5);load_objects(j,"comp_time_ledger",6);load_objects(j,"rest_periods",7);load_objects(j,"month_closures",8);free(j);return 1;}

static int save_data(void){
    char tmp[SPATH+8],now[32];FILE*f;size_t i;snprintf(tmp,sizeof tmp,"%s.tmp",data_path);f=fopen(tmp,"wb");if(!f)return 0;now_s(now,sizeof now);fprintf(f,"{\n  \"version\": %d,\n",APP_VERSION);
#define BEGIN_ARRAY(k) fprintf(f,"  \"%s\": [\n",k)
#define END_ARRAY(last) fprintf(f,"  ]%s\n",last?"":",")
#define OBJ_BEGIN(i) fprintf(f,"    {\n")
#define OBJ_END(i,n) fprintf(f,"    }%s\n",(i)+1<(n)?",":"")
    BEGIN_ARRAY("holidays");for(i=0;i<g.nh;i++){Holiday*x=&g.holidays[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"date",x->date,1);keystr(f,"name",x->name,0);OBJ_END(i,g.nh);}END_ARRAY(0);
    BEGIN_ARRAY("work_records");for(i=0;i<g.nw;i++){Work*x=&g.works[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"date",x->date,1);keystr(f,"start",x->start,1);keystr(f,"end",x->end,1);keyint(f,"actual_minutes",x->actual,1);keyint(f,"basic_minutes",x->basic,1);keyint(f,"overtime_minutes",x->overtime,1);keystr(f,"note",x->note,0);OBJ_END(i,g.nw);}END_ARRAY(0);
    BEGIN_ARRAY("leaves");for(i=0;i<g.nl;i++){Leave*x=&g.leaves[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"date",x->date,1);keystr(f,"type",x->type,1);keyint(f,"actual_minutes",x->actual,1);keyint(f,"rounded_minutes",x->rounded,1);keybool(f,"work_credit",x->credit,1);keystr(f,"pay_effect",x->pay,0);OBJ_END(i,g.nl);}END_ARRAY(0);
    BEGIN_ARRAY("mandatory_attendance");for(i=0;i<g.nm;i++){Mandatory*x=&g.mandatory[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"date",x->date,1);keystr(f,"start",x->start,1);keystr(f,"end",x->end,1);keystr(f,"notice_date",x->notice,1);keystr(f,"reason",x->reason,0);OBJ_END(i,g.nm);}END_ARRAY(0);
    BEGIN_ARRAY("overtime_authorizations");for(i=0;i<g.na;i++){Overtime*x=&g.auth[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"date",x->date,1);keyint(f,"minutes",x->minutes,1);keyint(f,"used_minutes",x->used,1);keystr(f,"settlement",x->settlement,1);keystr(f,"note",x->note,0);OBJ_END(i,g.na);}END_ARRAY(0);
    BEGIN_ARRAY("comp_time_ledger");for(i=0;i<g.nc;i++){Comp*x=&g.comp[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"date",x->date,1);keyint(f,"minutes",x->minutes,1);keystr(f,"source_work_id",x->source,1);keystr(f,"authorization_id",x->authorization,1);keystr(f,"note",x->note,0);OBJ_END(i,g.nc);}END_ARRAY(0);
    BEGIN_ARRAY("rest_periods");for(i=0;i<g.nr;i++){Rest*x=&g.rests[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"start",x->start,1);keystr(f,"end",x->end,1);keyint(f,"units",x->units,1);keystr(f,"note",x->note,0);OBJ_END(i,g.nr);}END_ARRAY(0);
    BEGIN_ARRAY("month_closures");for(i=0;i<g.ncl;i++){Closure*x=&g.closures[i];OBJ_BEGIN(i);keystr(f,"id",x->id,1);keystr(f,"month",x->month,1);keystr(f,"closed_at",x->closed_at,1);fprintf(f,"      \"snapshot\": {\n");keyint(f,"required",x->required,1);keyint(f,"basic_work",x->basic,1);keyint(f,"leave_credit",x->leave_credit,1);keyint(f,"remaining",x->remaining,1);keyint(f,"overtime",x->overtime,1);keyint(f,"rest_entitlement",x->rest_entitlement,1);keyint(f,"rest_used",x->rest_used,0);fprintf(f,"      },\n");keybool(f,"quarterly_review_flag",x->quarterly,0);OBJ_END(i,g.ncl);}END_ARRAY(0);
    keystr(f,"updated_at",now,0);fprintf(f,"}\n");if(fclose(f)!=0)return 0;
#ifdef _WIN32
    if(!MoveFileExA(tmp,data_path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){remove(tmp);return 0;}
#else
    if(rename(tmp,data_path)!=0){remove(tmp);return 0;}
#endif
    return 1;
}

static int hcount(int y,int m){size_t i;int n=0;for(i=0;i<g.nh;i++)if(same_month(g.holidays[i].date,y,m))n++;return n;}
static Totals totals(int y,int m){Totals t;size_t i;memset(&t,0,sizeof t);t.required=((dim(y,m)-weekends(y,m)-hcount(y,m))*8*60);if(t.required<0)t.required=0;for(i=0;i<g.nw;i++)if(same_month(g.works[i].date,y,m)){t.basic+=g.works[i].basic;t.overtime+=g.works[i].overtime;}for(i=0;i<g.nl;i++)if(same_month(g.leaves[i].date,y,m)&&g.leaves[i].credit)t.leave_credit+=g.leaves[i].rounded;for(i=0;i<g.nr;i++)if(same_month(g.rests[i].start,y,m))t.rest_used+=g.rests[i].units;t.remaining=t.required-t.basic-t.leave_credit;if(t.remaining<0)t.remaining=0;t.rest_entitlement=weekends(y,m)+hcount(y,m);return t;}
static void print_month(int y,int m,int do_pause){Totals t=totals(y,m);char a[32],b[32],c[32],d[32],e[32];fmt_minutes(t.required,a);fmt_minutes(t.basic,b);fmt_minutes(t.leave_credit,c);fmt_minutes(t.remaining,d);fmt_minutes(t.overtime,e);printf("\n%04d-%02d 月度時間帳\n",y,m);rule('=');printf("基本工時義務：       %s\n已記錄基本工作：     %s\n抵充基本工時之請假： %s\n尚待履行：           %s\n公司授權額外／加班： %s\n24h休息權：          %d / %d R\n關帳狀態：           %s\n",a,b,c,d,e,t.rest_used,t.rest_entitlement,month_closed(y,m)?"已關帳":"未關帳");if(do_pause)pause_enter();}

static void annual(void){int y=input_int("試算年份：",1,9999),m,tq=0,tr=0;printf("\n%d 年度試算\n",y);rule('=');puts("月份  天數  六日  國定假日  基本工時  24h休息權");for(m=1;m<=12;m++){int w=weekends(y,m),h=hcount(y,m),q=totals(y,m).required/60,r=w+h;tq+=q;tr+=r;printf("%2d月  %4d  %4d  %8d  %6d 小時  %7d R\n",m,dim(y,m),w,h,q,r);}rule('-');printf("全年基本工時：%d 小時\n全年24小時完整休息權：%d R（共 %d 小時）\n",tq,tr,tr*24);pause_enter();}

static void holiday_menu(void){for(;;){int c=choice("\n【國定假日】1新增 2依年度列出 3刪除 0返回\n選擇：",0,3);if(!c)return;if(c==1){Holiday*x;int y,m,d;if(g.nh>=MAX_ITEMS){puts("容量已滿。");continue;}x=&g.holidays[g.nh];if(!input_date_value("日期（YYYY-MM-DD）：",x->date,&y,&m,&d)||!ensure_open(y,m))continue;{size_t i;int dup=0;for(i=0;i<g.nh;i++)if(!strcmp(g.holidays[i].date,x->date))dup=1;if(dup){puts("該日期已存在。");continue;}}read_line("假日名稱：",x->name,sizeof x->name,0);make_id(x->id);g.nh++;save_data();puts("已儲存。");}else if(c==2){int y=input_int("年度：",1,9999);size_t i,n=0;for(i=0;i<g.nh;i++)if(same_month(g.holidays[i].date,y,atoi(g.holidays[i].date+5))){printf("%s  %s  %s\n",g.holidays[i].id,g.holidays[i].date,g.holidays[i].name);n++;}if(!n)puts("尚無資料。");}else{char id[SID];size_t i;read_line("要刪除的 ID：",id,sizeof id,0);for(i=0;i<g.nh;i++)if(!strcmp(g.holidays[i].id,id)){int y,m,d;parse_date(g.holidays[i].date,&y,&m,&d);if(!ensure_open(y,m))break;memmove(&g.holidays[i],&g.holidays[i+1],(g.nh-i-1)*sizeof(Holiday));g.nh--;save_data();puts("已刪除。");break;}if(i==g.nh)puts("找不到該 ID。");}}}

static int ot_available(const char*date){size_t i;int n=0;for(i=0;i<g.na;i++)if(!strcmp(g.auth[i].date,date))n+=g.auth[i].minutes-g.auth[i].used;return n;}
static void consume_ot(const char*date,int mins,const char*wid){size_t i;for(i=0;i<g.na&&mins>0;i++)if(!strcmp(g.auth[i].date,date)){int av=g.auth[i].minutes-g.auth[i].used,take=mins<av?mins:av;if(take<=0)continue;g.auth[i].used+=take;mins-=take;if(!strcmp(g.auth[i].settlement,"comp_time")&&g.nc<MAX_ITEMS){Comp*x=&g.comp[g.nc++];memset(x,0,sizeof*x);make_id(x->id);copy_s(x->date,sizeof x->date,date);x->minutes=take;copy_s(x->source,sizeof x->source,wid);copy_s(x->authorization,sizeof x->authorization,g.auth[i].id);copy_s(x->note,sizeof x->note,"公司授權加班轉補休");}}}
static void add_work(void){Work*x;int y,m,d,s,e,dur,basic,ot,av;Totals t;if(g.nw>=MAX_ITEMS){puts("容量已滿。");return;}x=&g.works[g.nw];memset(x,0,sizeof*x);puts("\n新增每日工作紀錄（禁止跨日、跨月）");if(!input_date_value("日期（YYYY-MM-DD）：",x->date,&y,&m,&d)||!ensure_open(y,m))return;if(!input_time_value("開始時間（HH:MM）：",x->start,&s)||!input_time_value("結束時間（HH:MM）：",x->end,&e))return;if(e<=s){puts("結束時間必須晚於開始時間；禁止跨日。");return;}dur=e-s;t=totals(y,m);basic=dur<t.remaining?dur:t.remaining;ot=dur-basic;av=ot_available(x->date);if(ot>av){char a[32],b[32];fmt_minutes(ot,a);fmt_minutes(av,b);printf("無法儲存：基本工時完成後自動鎖定；需授權 %s，當日僅剩 %s。\n",a,b);return;}read_line("工作說明（可空白）：",x->note,sizeof x->note,1);make_id(x->id);x->actual=dur;x->basic=basic;x->overtime=ot;consume_ot(x->date,ot,x->id);g.nw++;save_data();{char a[32],b[32];fmt_minutes(basic,a);fmt_minutes(ot,b);printf("已儲存：基本 %s，加班 %s。\n",a,b);}}
static void work_menu(void){for(;;){int c=choice("\n【工作紀錄】1新增 2依月列出 0返回\n選擇：",0,2);if(!c)return;if(c==1)add_work();else{int y,m;size_t i,n=0;if(!input_month_value(&y,&m))return;for(i=0;i<g.nw;i++)if(same_month(g.works[i].date,y,m)){char a[32],b[32];fmt_minutes(g.works[i].basic,a);fmt_minutes(g.works[i].overtime,b);printf("%s %s %s-%s 基本%s 加班%s %s\n",g.works[i].id,g.works[i].date,g.works[i].start,g.works[i].end,a,b,g.works[i].note);n++;}if(!n)puts("該月尚無工作紀錄。");}}}
static void leave_menu(void){for(;;){int c=choice("\n【請假帳】1新增 2依月列出 0返回\n選擇：",0,2);if(!c)return;if(c==1){Leave*x;int y,m,d;if(g.nl>=MAX_ITEMS){puts("容量已滿。");continue;}x=&g.leaves[g.nl];memset(x,0,sizeof*x);if(!input_date_value("日期（YYYY-MM-DD）：",x->date,&y,&m,&d)||!ensure_open(y,m))continue;read_line("假別名稱：",x->type,sizeof x->type,0);x->actual=input_int("實際請假分鐘數：",1,100000);x->rounded=((x->actual+4)/5)*5;x->credit=choice("是否抵充基本工時？1是 0否：",0,1);read_line("薪資效果（有薪／半薪／無薪／未定）：",x->pay,sizeof x->pay,0);make_id(x->id);g.nl++;save_data();printf("已儲存；5分鐘向上取整為 %d 分鐘。\n",x->rounded);}else{int y,m;size_t i,n=0;input_month_value(&y,&m);for(i=0;i<g.nl;i++)if(same_month(g.leaves[i].date,y,m)){printf("%s %s %s 實際%d／結算%d分 抵工時=%s %s\n",g.leaves[i].id,g.leaves[i].date,g.leaves[i].type,g.leaves[i].actual,g.leaves[i].rounded,g.leaves[i].credit?"是":"否",g.leaves[i].pay);n++;}if(!n)puts("該月尚無請假紀錄。");}}}
static void mandatory_menu(void){for(;;){int c=choice("\n【公司指定出勤】1新增 2依月列出 0返回\n選擇：",0,2);if(!c)return;if(c==1){Mandatory*x;int y,m,d,ny,nm,nd,s,e;if(g.nm>=MAX_ITEMS){puts("容量已滿。");continue;}x=&g.mandatory[g.nm];memset(x,0,sizeof*x);input_date_value("指定日期（YYYY-MM-DD）：",x->date,&y,&m,&d);if(!ensure_open(y,m))continue;input_time_value("開始時間（HH:MM）：",x->start,&s);input_time_value("結束時間（HH:MM）：",x->end,&e);if(e<=s){puts("結束必須晚於開始；禁止跨日。");continue;}input_date_value("公司通知日期（YYYY-MM-DD）：",x->notice,&ny,&nm,&nd);if(ny>y||(ny==y&&nm>=m)){puts("未儲存：必須在上個月或更早通知。");continue;}read_line("指定原因：",x->reason,sizeof x->reason,0);make_id(x->id);g.nm++;save_data();puts("已儲存；基本工時歸零後的計價仍待制度／法律確認。");}else{int y,m;size_t i,n=0;input_month_value(&y,&m);for(i=0;i<g.nm;i++)if(same_month(g.mandatory[i].date,y,m)){printf("%s %s %s-%s 通知日%s %s\n",g.mandatory[i].id,g.mandatory[i].date,g.mandatory[i].start,g.mandatory[i].end,g.mandatory[i].notice,g.mandatory[i].reason);n++;}if(!n)puts("該月尚無公司指定出勤。");}}}
static void overtime_menu(void){for(;;){int c=choice("\n【加班授權／補休帳】1新增授權 2依月列出 3補休帳 0返回\n選擇：",0,3);if(!c)return;if(c==1){Overtime*x;int y,m,d,mode;if(g.na>=MAX_ITEMS){puts("容量已滿。");continue;}x=&g.auth[g.na];memset(x,0,sizeof*x);input_date_value("日期（YYYY-MM-DD）：",x->date,&y,&m,&d);if(!ensure_open(y,m))continue;x->minutes=input_int("授權分鐘數：",1,100000);mode=choice("結算：1加班費 2補休：",1,2);copy_s(x->settlement,sizeof x->settlement,mode==1?"pay":"comp_time");read_line("授權說明：",x->note,sizeof x->note,0);make_id(x->id);g.na++;save_data();puts("已儲存公司授權。");}else if(c==2){int y,m;size_t i,n=0;input_month_value(&y,&m);for(i=0;i<g.na;i++)if(same_month(g.auth[i].date,y,m)){printf("%s %s 授權%d分 已用%d分 %s %s\n",g.auth[i].id,g.auth[i].date,g.auth[i].minutes,g.auth[i].used,!strcmp(g.auth[i].settlement,"pay")?"加班費":"補休",g.auth[i].note);n++;}if(!n)puts("該月尚無加班授權。");}else{size_t i;int sum=0;for(i=0;i<g.nc;i++){printf("%s %s +%d分 %s\n",g.comp[i].id,g.comp[i].date,g.comp[i].minutes,g.comp[i].note);sum+=g.comp[i].minutes;}printf("補休帳累計（尚未定義消耗規則）：%d 分鐘\n",sum);}}}

static int add_days_ymd(int y,int m,int d,int days,int*oy,int*om,int*od){while(days--){d++;if(d>dim(y,m)){d=1;m++;if(m>12){m=1;y++;if(y>9999)return 0;}}}*oy=y;*om=m;*od=d;return 1;}
static void rest_menu(void){for(;;){int c=choice("\n【24小時完整休息權】1登錄 2依月列出 0返回\n選擇：",0,2);if(!c)return;if(c==1){Rest*x;char datev[SDATE],tm[STIME];int y,m,d,hmin,u,ey,em,ed;Totals t;if(g.nr>=MAX_ITEMS){puts("容量已滿。");continue;}x=&g.rests[g.nr];memset(x,0,sizeof*x);input_date_value("休息開始日期（YYYY-MM-DD）：",datev,&y,&m,&d);input_time_value("開始時間（HH:MM）：",tm,&hmin);u=input_int("連續24小時單位數 R：",1,100);if(!add_days_ymd(y,m,d,u,&ey,&em,&ed)||em!=m||ey!=y){puts("未儲存：一筆休息區間不得跨月。");continue;}if(!ensure_open(y,m))continue;t=totals(y,m);if(t.rest_used+u>t.rest_entitlement){printf("未儲存：本月權利%d R，已登錄%d R。\n",t.rest_entitlement,t.rest_used);continue;}snprintf(x->start,sizeof x->start,"%s %s",datev,tm);snprintf(x->end,sizeof x->end,"%04d-%02d-%02d %s",ey,em,ed,tm);x->units=u;read_line("說明（可空白）：",x->note,sizeof x->note,1);make_id(x->id);g.nr++;save_data();printf("已儲存 %d R：%s 至 %s。\n",u,x->start,x->end);}else{int y,m;size_t i,n=0;input_month_value(&y,&m);for(i=0;i<g.nr;i++)if(same_month(g.rests[i].start,y,m)){printf("%s %s -> %s %d R %s\n",g.rests[i].id,g.rests[i].start,g.rests[i].end,g.rests[i].units,g.rests[i].note);n++;}if(!n)puts("該月尚無休息區間。");}}}
static void close_month(void){int y,m;Totals t;Closure*x;if(!input_month_value(&y,&m))return;if(month_closed(y,m)){puts("該月已關帳。");pause_enter();return;}print_month(y,m,0);if(!choice("確定關帳並鎖定？1是 0否：",0,1)){puts("已取消。");pause_enter();return;}if(g.ncl>=MAX_ITEMS){puts("容量已滿。");return;}t=totals(y,m);x=&g.closures[g.ncl++];memset(x,0,sizeof*x);make_id(x->id);snprintf(x->month,sizeof x->month,"%04d-%02d",y,m);now_s(x->closed_at,sizeof x->closed_at);x->required=t.required;x->basic=t.basic;x->leave_credit=t.leave_credit;x->remaining=t.remaining;x->overtime=t.overtime;x->rest_entitlement=t.rest_entitlement;x->rest_used=t.rest_used;x->quarterly=(m==3||m==6||m==9||m==12);save_data();printf("已關帳。%s\n",x->quarterly?"本月為季末，季度旗標已開啟。":"");pause_enter();}

static void init_paths(const char*argv0){char p[SPATH-64],*s1,*s2;copy_s(p,sizeof p,argv0&&*argv0?argv0:".");
#ifdef _WIN32
    {DWORD n=GetModuleFileNameA(NULL,p,(DWORD)sizeof p);if(!n||n>=sizeof p)copy_s(p,sizeof p,argv0);}
#endif
    s1=strrchr(p,'/');s2=strrchr(p,'\\');if(!s1||(s2&&s2>s1))s1=s2;if(s1)*s1='\0';else copy_s(p,sizeof p,".");snprintf(data_path,sizeof data_path,"%s%c%s",p,
#ifdef _WIN32
    '\\',
#else
    '/',
#endif
    "time_account_data.json");snprintf(error_path,sizeof error_path,"%s%c%s",p,
#ifdef _WIN32
    '\\',
#else
    '/',
#endif
    "time_account_error.log");}
static void log_error(const char*s){FILE*f=fopen(error_path,"ab");char n[32];if(!f)return;now_s(n,sizeof n);fprintf(f,"%s %s\n",n,s);fclose(f);}
static void on_signal(int sig){char b[64];snprintf(b,sizeof b,"fatal signal %d",sig);log_error(b);signal(sig,SIG_DFL);raise(sig);}
static void setup_console(void){
#ifdef _WIN32
    if(!GetConsoleWindow()) AllocConsole();
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    signal(SIGABRT,on_signal);signal(SIGFPE,on_signal);signal(SIGILL,on_signal);signal(SIGSEGV,on_signal);
}
static void menu(void){for(;;){int c,y,m;printf("\n");rule('=');printf("自主月結時間帳戶制試算器 v%d（純 C11 單檔版）\nQ=[(D-S)×8]-(H×8)；R=S+H；1R=連續24小時\n",APP_VERSION);rule('=');puts("1. 年度試算\n2. 月度時間帳\n3. 國定假日\n4. 每日工作紀錄\n5. 請假帳（5分鐘向上取整）\n6. 公司指定出勤\n7. 加班授權／補休帳\n8. 24小時完整休息權\n9. 月底關帳／季度旗標\n10. 顯示資料檔位置\n0. 儲存並離開");c=choice("請選擇功能：",0,10);if(!c){if(!save_data())puts("警告：資料儲存失敗。");else puts("資料已儲存，程式結束。");return;}switch(c){case 1:annual();break;case 2:if(input_month_value(&y,&m))print_month(y,m,1);break;case 3:holiday_menu();break;case 4:work_menu();break;case 5:leave_menu();break;case 6:mandatory_menu();break;case 7:overtime_menu();break;case 8:rest_menu();break;case 9:close_month();break;case 10:printf("\n資料檔：%s\n錯誤紀錄：%s\n",data_path,error_path);pause_enter();break;}}}

int main(int argc,char**argv){int rc=0;(void)argc;setup_console();init_paths(argv?argv[0]:NULL);printf("正在啟動自主月結時間帳戶制試算器 v%d...\n資料檔：%s\n",APP_VERSION,data_path);if(!load_data()){fprintf(stderr,"無法讀取資料檔：%s\n",strerror(errno));log_error("cannot load data");rc=1;}else{if(!save_data()){fprintf(stderr,"無法建立／更新資料檔：%s\n",strerror(errno));log_error("cannot save data");rc=1;}else menu();}
#ifdef _WIN32
    if(IsDebuggerPresent()==FALSE)pause_enter();
#endif
    return rc;}
