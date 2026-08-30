/*
 * svkit.c - SoraVoice JP kit: apply / verify tool for the end user.
 *
 *   svkit apply  <gamedir> <kitdir>     read patch\manifest.txt; for each scena:
 *                                       extract the original from <gamedir>\<archive>.dat/.dir
 *                                       (Falcom BZ decompression), check its SHA-256, apply the
 *                                       .svd delta, check the result's SHA-256, write it to
 *                                       <gamedir>\voice\scena\<name>. Never touches the exe.
 *   svkit verify <gamedir> <kitdir>     check that voice\scena\<name> matches manifest out_sha256
 *   svkit ogg    <gamedir> <kitdir>     count voice\ogg\ch*.ogg against patch\ogg_expected.txt
 *   svkit extract <gamedir> <archive> <name> <outfile>   (debug) extract one original file
 *
 * Output is ASCII only; the calling .bat prints the localized messages.
 * Exit code: 0 = all OK, 1 = something failed / mismatched, 2 = usage / I/O error.
 *
 * Decompression follows Aureole-Suite/Falcompress (Kyuuhachi) src/bzip/decompress.rs + src/ed6.rs.
 * SHA-256 is a straightforward FIPS 180-4 implementation.
 *
 * Build (VS Build Tools x86, XP-capable with YY-Thunks):
 *   cl /nologo /O2 /MT /W3 svkit.c /link /SUBSYSTEM:CONSOLE,5.01 YY_Thunks_for_WinXP.obj /OUT:svkit.exe
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <direct.h>
#include <io.h>
#include <windows.h>

/* ------------------------------------------------------------------ SHA-256 */
typedef struct { uint32_t h[8]; uint64_t len; uint8_t buf[64]; size_t n; } sha256_t;
static const uint32_t K256[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x,n) (((x)>>(n))|((x)<<(32-(n))))
static void sha256_block(sha256_t *s, const uint8_t *p) {
    uint32_t w[64], a,b,c,d,e,f,g,h,t1,t2; int i;
    for (i=0;i<16;i++) w[i]=(uint32_t)p[4*i]<<24|(uint32_t)p[4*i+1]<<16|(uint32_t)p[4*i+2]<<8|p[4*i+3];
    for (;i<64;i++){uint32_t s0=ROR(w[i-15],7)^ROR(w[i-15],18)^(w[i-15]>>3),s1=ROR(w[i-2],17)^ROR(w[i-2],19)^(w[i-2]>>10);w[i]=w[i-16]+s0+w[i-7]+s1;}
    a=s->h[0];b=s->h[1];c=s->h[2];d=s->h[3];e=s->h[4];f=s->h[5];g=s->h[6];h=s->h[7];
    for (i=0;i<64;i++){t1=h+(ROR(e,6)^ROR(e,11)^ROR(e,25))+((e&f)^(~e&g))+K256[i]+w[i];t2=(ROR(a,2)^ROR(a,13)^ROR(a,22))+((a&b)^(a&c)^(b&c));h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}
    s->h[0]+=a;s->h[1]+=b;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;s->h[5]+=f;s->h[6]+=g;s->h[7]+=h;
}
static void sha256_init(sha256_t *s){static const uint32_t iv[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};memcpy(s->h,iv,32);s->len=0;s->n=0;}
static void sha256_update(sha256_t *s,const uint8_t *p,size_t n){s->len+=n;while(n){size_t k=64-s->n;if(k>n)k=n;memcpy(s->buf+s->n,p,k);s->n+=k;p+=k;n-=k;if(s->n==64){sha256_block(s,s->buf);s->n=0;}}}
static void sha256_final(sha256_t *s,uint8_t out[32]){uint64_t bits=s->len*8;int i;uint8_t pad=0x80;sha256_update(s,&pad,1);uint8_t z=0;while(s->n!=56)sha256_update(s,&z,1);uint8_t L[8];for(i=0;i<8;i++)L[i]=(uint8_t)(bits>>(56-8*i));sha256_update(s,L,8);for(i=0;i<8;i++){out[4*i]=(uint8_t)(s->h[i]>>24);out[4*i+1]=(uint8_t)(s->h[i]>>16);out[4*i+2]=(uint8_t)(s->h[i]>>8);out[4*i+3]=(uint8_t)s->h[i];}}
static void sha256_hex(const uint8_t *p,size_t n,char hex[65]){sha256_t s;uint8_t d[32];int i;sha256_init(&s);sha256_update(&s,p,n);sha256_final(&s,d);for(i=0;i<32;i++)sprintf(hex+2*i,"%02x",d[i]);hex[64]=0;}

/* ------------------------------------------------------------------ growable buffer */
typedef struct { uint8_t *p; size_t n, cap; } buf_t;
static void buf_reserve(buf_t *b,size_t need){if(b->cap>=need)return;size_t c=b->cap?b->cap:4096;while(c<need)c*=2;b->p=(uint8_t*)realloc(b->p,c);if(!b->p){fprintf(stderr,"out of memory\n");exit(2);}b->cap=c;}
static void buf_push(buf_t *b,uint8_t v){buf_reserve(b,b->n+1);b->p[b->n++]=v;}
static void buf_append(buf_t *b,const uint8_t *p,size_t n){buf_reserve(b,b->n+n);memcpy(b->p+b->n,p,n);b->n+=n;}

/* The buffer is always NUL-terminated one byte past *n, so the text files
   (manifest.txt, ogg_expected.txt) can be walked with strtok. */
static uint8_t *read_file(const char *path,size_t *n){FILE*f=fopen(path,"rb");if(!f)return NULL;fseek(f,0,SEEK_END);long L=ftell(f);fseek(f,0,SEEK_SET);uint8_t*p=(uint8_t*)malloc((L>0?(size_t)L:0)+1);if(!p){fclose(f);return NULL;}if(L>0&&fread(p,1,L,f)!=(size_t)L){fclose(f);free(p);return NULL;}fclose(f);p[L>0?L:0]=0;*n=(size_t)L;return p;}
static int write_file(const char *path,const uint8_t *p,size_t n){FILE*f=fopen(path,"wb");if(!f)return 0;int ok=fwrite(p,1,n,f)==n;fclose(f);return ok;}

/* ------------------------------------------------------------------ Falcom BZ decompress */
typedef struct { const uint8_t *d; size_t pos, len; uint16_t bits, nextbit; int err; } bits_t;
static uint8_t br_u8(bits_t *b){if(b->pos>=b->len){b->err=1;return 0;}return b->d[b->pos++];}
static uint16_t br_u16(bits_t *b){uint16_t lo=br_u8(b),hi=br_u8(b);return (uint16_t)(lo|(hi<<8));}
static void br_renew(bits_t *b){b->bits=br_u16(b);b->nextbit=1;}
static int br_bit(bits_t *b){if(b->nextbit==0)br_renew(b);int v=(b->bits&b->nextbit)!=0;b->nextbit<<=1;return v;}
static size_t br_bits(bits_t *b,int n){size_t x=0;int i;for(i=0;i<n%8;i++)x=(x<<1)|(size_t)br_bit(b);for(i=0;i<n/8;i++)x=(x<<8)|br_u8(b);return x;}
static size_t br_count(bits_t *b){if(br_bit(b))return 2;if(br_bit(b))return 3;if(br_bit(b))return 4;if(br_bit(b))return 5;if(br_bit(b))return 6+br_bits(b,3);return 14+br_bits(b,8);}
static int out_repeat(buf_t *o,size_t start,size_t n,size_t off){if(off<1||off>o->n-start)return 0;while(n--){buf_push(o,o->p[o->n-off]);}return 1;}
static int out_const(buf_t *o,size_t n,uint8_t v){while(n--)buf_push(o,v);return 1;}

/* returns bytes consumed, or 0 on error */
static size_t bz_mode2(const uint8_t *d,size_t len,buf_t *o){
    bits_t b={d,0,len,0,0,0}; size_t start=o->n; br_renew(&b); b.nextbit<<=8;
    for(;;){
        if(b.err)return 0;
        if(!br_bit(&b)){buf_push(o,br_u8(&b));}
        else if(!br_bit(&b)){size_t off=br_bits(&b,8);size_t n=br_count(&b);if(!out_repeat(o,start,n,off))return 0;}
        else{size_t v=br_bits(&b,13);if(v==0)break;if(v==1){size_t n=br_bit(&b)?br_bits(&b,12):br_bits(&b,4);uint8_t c=br_u8(&b);out_const(o,14+n,c);}else{size_t n=br_count(&b);if(!out_repeat(o,start,n,v))return 0;}}
    }
    return b.err?0:b.pos;
}
static size_t bz_mode1(const uint8_t *d,size_t len,buf_t *o){
    size_t pos=0,start=o->n,last=0;
    while(pos<len){
        uint8_t c=d[pos++];
        if((c&0xC0)==0x00){size_t x=(c>>5)&1,n=c&0x1F;if(x){if(pos>=len)return 0;n=(n<<8)|d[pos++];}if(pos+n>len)return 0;buf_append(o,d+pos,n);pos+=n;}
        else if((c&0xE0)==0x40){size_t x=(c>>4)&1,n=c&0x0F;if(x){if(pos>=len)return 0;n=(n<<8)|d[pos++];}if(pos>=len)return 0;out_const(o,4+n,d[pos++]);}
        else if((c&0xE0)==0x60){if(!out_repeat(o,start,c&0x1F,last))return 0;}
        else{size_t n=(c>>5)&3,off=c&0x1F;if(pos>=len)return 0;last=(off<<8)|d[pos++];if(!out_repeat(o,start,4+n,last))return 0;}
    }
    return pos;
}
static size_t bz_decompress(const uint8_t *d,size_t len,buf_t *o){if(len==0)return 0;return d[0]==0?bz_mode2(d,len,o):bz_mode1(d,len,o);}
/* ED6 framing: [u16 chunklen incl. itself][chunk][u8 more] ... */
static int ed6_decompress(const uint8_t *d,size_t len,buf_t *o){
    size_t pos=0;
    for(;;){
        if(pos+2>len)return 0;
        size_t chunklen=d[pos]|(d[pos+1]<<8);
        size_t end=pos+chunklen; if(end>len||chunklen<2)return 0;
        size_t used=bz_decompress(d+pos+2,chunklen-2,o);
        if(used==0||pos+2+used!=end)return 0;
        pos=end; if(pos>=len)return 0;
        if(d[pos++]==0)break;
    }
    return 1;
}

/* ------------------------------------------------------------------ .dir/.dat */
static int name12(const char *name,char out[13]){ /* "T0001" or "T0001._SN" -> "T0001   ._SN" */
    char base[16]="",ext[8]="._SN"; const char *dot=strrchr(name,'.');
    if(dot){size_t bl=dot-name;if(bl>8)return 0;memcpy(base,name,bl);base[bl]=0;strncpy(ext,dot,7);ext[7]=0;}
    else{if(strlen(name)>8)return 0;strcpy(base,name);}
    if(strlen(ext)!=4)return 0;
    sprintf(out,"%-8s%s",base,ext); return 1;
}
static int dat_extract(const char *gamedir,const char *archive,const char *n12,buf_t *out){
    char p[MAX_PATH]; size_t dn; uint8_t *dir;
    sprintf(p,"%s\\%s.dir",gamedir,archive); dir=read_file(p,&dn);
    if(!dir||dn<16||memcmp(dir,"LB DIR\x1a\0",8)!=0){printf("  cannot read %s\n",p);free(dir);return 0;}
    uint32_t cnt=dir[8]|dir[9]<<8|dir[10]<<16|dir[11]<<24; uint32_t i; uint32_t csize=0,off=0; int found=0;
    for(i=0;i<cnt&&16+36*(i+1)<=dn;i++){const uint8_t*e=dir+16+36*i;if(memcmp(e,n12,12)==0){csize=e[16]|e[17]<<8|e[18]<<16|e[19]<<24;off=e[32]|e[33]<<8|e[34]<<16|e[35]<<24;found=1;break;}}
    free(dir);
    if(!found||csize==0){printf("  %s not found in %s.dir\n",n12,archive);return 0;}
    sprintf(p,"%s\\%s.dat",gamedir,archive); FILE*f=fopen(p,"rb"); if(!f){printf("  cannot open %s\n",p);return 0;}
    uint8_t *raw=(uint8_t*)malloc(csize); fseek(f,(long)off,SEEK_SET); size_t got=fread(raw,1,csize,f); fclose(f);
    if(got!=csize){printf("  short read in %s\n",p);free(raw);return 0;}
    out->n=0; int ok=ed6_decompress(raw,csize,out); free(raw);
    if(!ok)printf("  decompression failed for %s\n",n12);
    return ok;
}

/* ------------------------------------------------------------------ SVD delta */
static int svd_apply(const uint8_t *orig,size_t on,const uint8_t *svd,size_t sn,buf_t *out){
    if(sn<13||memcmp(svd,"SVD1",4)!=0)return 0;
    uint32_t olen=svd[4]|svd[5]<<8|svd[6]<<16|svd[7]<<24, xlen=svd[8]|svd[9]<<8|svd[10]<<16|svd[11]<<24;
    if(olen!=on)return 0; size_t p=12; out->n=0;
    for(;;){
        if(p>=sn)return 0; uint8_t op=svd[p++];
        if(op==0xFF)break;
        if(op==0){if(p+8>sn)return 0;uint32_t off=svd[p]|svd[p+1]<<8|svd[p+2]<<16|svd[p+3]<<24,ln=svd[p+4]|svd[p+5]<<8|svd[p+6]<<16|svd[p+7]<<24;p+=8;if((size_t)off+ln>on)return 0;buf_append(out,orig+off,ln);}
        else if(op==1){if(p+4>sn)return 0;uint32_t ln=svd[p]|svd[p+1]<<8|svd[p+2]<<16|svd[p+3]<<24;p+=4;if(p+ln>sn)return 0;buf_append(out,svd+p,ln);p+=ln;}
        else return 0;
    }
    return out->n==xlen;
}

/* ------------------------------------------------------------------ manifest */
typedef struct { char name[16],archive[32],orig_sha[65],out_sha[65],svd[64],svd_sha[65]; size_t orig_size,out_size; } row_t;
static int read_manifest(const char *kitdir,row_t **rows){
    char p[MAX_PATH]; sprintf(p,"%s\\patch\\manifest.txt",kitdir);
    size_t n; uint8_t *t=read_file(p,&n); if(!t){printf("cannot read %s\n",p);return -1;}
    int cap=64,cnt=0; row_t *r=(row_t*)malloc(cap*sizeof(row_t));
    char *s=(char*)t,*line; if(n>=3&&(uint8_t)s[0]==0xEF)s+=3; /* BOM */
    for(line=strtok(s,"\r\n");line;line=strtok(NULL,"\r\n")){
        if(line[0]=='#'||!line[0])continue;
        char *f[8]; int k=0; char *q=line; f[k++]=q;
        while(*q&&k<8){if(*q=='\t'){*q=0;f[k++]=q+1;}q++;}
        if(k<8)continue;
        if(cnt==cap){cap*=2;r=(row_t*)realloc(r,cap*sizeof(row_t));}
        row_t *o=&r[cnt++]; memset(o,0,sizeof(*o));
        strncpy(o->name,f[0],15);strncpy(o->archive,f[1],31);o->orig_size=(size_t)atol(f[2]);strncpy(o->orig_sha,f[3],64);
        o->out_size=(size_t)atol(f[4]);strncpy(o->out_sha,f[5],64);strncpy(o->svd,f[6],63);strncpy(o->svd_sha,f[7],64);
    }
    free(t); *rows=r; return cnt;
}

/* ------------------------------------------------------------------ commands */
static int cmd_apply(const char *game,const char *kit,int verify_only){
    row_t *rows; int n=read_manifest(kit,&rows); if(n<0)return 2;
    char p[MAX_PATH]; buf_t orig={0},out={0}; char hex[65]; int ok=0,skip=0,fail=0,i;
    if(!verify_only){sprintf(p,"%s\\voice",game);_mkdir(p);sprintf(p,"%s\\voice\\scena",game);_mkdir(p);}
    for(i=0;i<n;i++){
        row_t *r=&rows[i]; char n12[13]; if(!name12(r->name,n12)){printf("[FAIL] %-10s bad name\n",r->name);fail++;continue;}
        if(verify_only){
            sprintf(p,"%s\\voice\\scena\\%s",game,n12); size_t fn; uint8_t *f=read_file(p,&fn);
            if(!f){printf("[MISSING] %s\n",n12);fail++;continue;}
            sha256_hex(f,fn,hex); free(f);
            if(fn==r->out_size&&_stricmp(hex,r->out_sha)==0)ok++; else{printf("[DIFF] %s\n",n12);fail++;}
            continue;
        }
        if(!dat_extract(game,r->archive,n12,&orig)){printf("[FAIL] %-12s original not readable\n",n12);fail++;continue;}
        sha256_hex(orig.p,orig.n,hex);
        if(orig.n!=r->orig_size||_stricmp(hex,r->orig_sha)!=0){printf("[SKIP] %-12s original differs (other version / already modified?)\n",n12);skip++;continue;}
        sprintf(p,"%s\\patch\\%s",kit,r->svd); size_t sn; uint8_t *svd=read_file(p,&sn);
        if(!svd){printf("[FAIL] %-12s missing %s\n",n12,r->svd);fail++;continue;}
        sha256_hex(svd,sn,hex);
        if(_stricmp(hex,r->svd_sha)!=0){printf("[FAIL] %-12s patch file corrupted\n",n12);free(svd);fail++;continue;}
        int a=svd_apply(orig.p,orig.n,svd,sn,&out); free(svd);
        if(!a){printf("[FAIL] %-12s delta apply error\n",n12);fail++;continue;}
        sha256_hex(out.p,out.n,hex);
        if(out.n!=r->out_size||_stricmp(hex,r->out_sha)!=0){printf("[FAIL] %-12s result hash mismatch\n",n12);fail++;continue;}
        sprintf(p,"%s\\voice\\scena\\%s",game,n12);
        if(!write_file(p,out.p,out.n)){printf("[FAIL] %-12s cannot write\n",n12);fail++;continue;}
        ok++;
    }
    printf("%s: %d ok, %d skipped, %d failed (of %d)\n",verify_only?"verify":"apply",ok,skip,fail,n);
    free(rows); free(orig.p); free(out.p);
    return (fail||skip)?1:0;
}
static int cmd_ogg(const char *game,const char *kit){
    char p[MAX_PATH]; sprintf(p,"%s\\patch\\ogg_expected.txt",kit); size_t n; uint8_t *t=read_file(p,&n);
    if(!t){printf("no ogg_expected.txt in kit; skipping detailed check\n");}
    /* count present */
    sprintf(p,"%s\\voice\\ogg\\ch*.ogg",game); struct _finddata_t fd; intptr_t h=_findfirst(p,&fd); long present=0;
    if(h!=-1){do{present++;}while(_findnext(h,&fd)==0);_findclose(h);}
    long expected=0,missing=0; int shown=0;
    if(t){char *s=(char*)t,*line;for(line=strtok(s,"\r\n");line;line=strtok(NULL,"\r\n")){if(!line[0]||line[0]=='#')continue;expected++;sprintf(p,"%s\\voice\\ogg\\%s",game,line);if(_access(p,0)!=0){missing++;if(shown<10){printf("[MISSING] %s\n",line);shown++;}}}free(t);}
    printf("ogg: %ld present, %ld expected, %ld missing\n",present,expected,missing);
    return (t&&missing)?1:0;
}
static int cmd_extract(const char *game,const char *archive,const char *name,const char *outp){
    char n12[13]; if(!name12(name,n12)){printf("bad name\n");return 2;} buf_t o={0};
    if(!dat_extract(game,archive,n12,&o))return 1; if(!write_file(outp,o.p,o.n)){printf("cannot write\n");return 2;}
    printf("%s: %u bytes\n",n12,(unsigned)o.n); return 0;
}

int main(int argc,char **argv){
    if(argc>=4&&strcmp(argv[1],"apply")==0)return cmd_apply(argv[2],argv[3],0);
    if(argc>=4&&strcmp(argv[1],"verify")==0)return cmd_apply(argv[2],argv[3],1);
    if(argc>=4&&strcmp(argv[1],"ogg")==0)return cmd_ogg(argv[2],argv[3]);
    if(argc>=6&&strcmp(argv[1],"extract")==0)return cmd_extract(argv[2],argv[3],argv[4],argv[5]);
    printf("svkit - SoraVoice JP kit tool\n"
           "  svkit apply   <gamedir> <kitdir>\n"
           "  svkit verify  <gamedir> <kitdir>\n"
           "  svkit ogg     <gamedir> <kitdir>\n"
           "  svkit extract <gamedir> <archive> <name> <outfile>\n");
    return 2;
}
