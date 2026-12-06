/* SPDX-License-Identifier: MIT */
#include "png_cover.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint32_t be32(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static uint8_t paeth(uint8_t a,uint8_t b,uint8_t c){
    int p=(int)a+(int)b-(int)c,pa=abs(p-(int)a),pb=abs(p-(int)b),pc=abs(p-(int)c);
    return pa<=pb&&pa<=pc?a:(pb<=pc?b:c);
}
int png_cover_load_rgba(const char *path,uint8_t **out,uint32_t *out_w,uint32_t *out_h){
    FILE *f=NULL;uint8_t *file=NULL,*idat=NULL,*raw=NULL,*rows=NULL,*rgba=NULL,*palette=NULL,*alpha=NULL;
    long flen;size_t pos=8,idat_len=0,idat_cap=0;uint32_t w=0,h=0;uint8_t depth=0,type=0;
    uint32_t palette_n=0,alpha_n=0;size_t bpp,rowbytes,raw_len,y,x;uLongf raw_cap;int result=-1;
    if(!path||!out||!out_w||!out_h)return -1;
    *out=NULL;*out_w=*out_h=0;
    f=fopen(path,"rb");if(!f)return -1;
    if(fseek(f,0,SEEK_END)!=0)goto done;
    flen=ftell(f);if(flen<33||flen>8*1024*1024)goto done;
    if(fseek(f,0,SEEK_SET)!=0)goto done;
    file=(uint8_t*)malloc((size_t)flen);if(!file)goto done;
    if(fread(file,1,(size_t)flen,f)!=(size_t)flen)goto done;
    if(memcmp(file,"\x89PNG\r\n\x1a\n",8)!=0)goto done;
    while(pos+12<=(size_t)flen){
        uint32_t n=be32(file+pos);const uint8_t *tag=file+pos+4,*data=file+pos+8;
        if((size_t)n>(size_t)flen-pos-12)goto done;
        if(!memcmp(tag,"IHDR",4)){
            if(n!=13)goto done;w=be32(data);h=be32(data+4);depth=data[8];type=data[9];
            if(!w||!h||w>320||h>448||depth!=8||data[10]!=0||data[11]!=0||data[12]!=0)goto done;
        }else if(!memcmp(tag,"PLTE",4)){
            if(n>768||n%3)goto done;palette=(uint8_t*)malloc(n);if(!palette)goto done;memcpy(palette,data,n);palette_n=n/3;
        }else if(!memcmp(tag,"tRNS",4)){
            if(n>256)goto done;alpha=(uint8_t*)malloc(n);if(!alpha)goto done;memcpy(alpha,data,n);alpha_n=n;
        }else if(!memcmp(tag,"IDAT",4)){
            if(idat_len+n>idat_cap){size_t nc=idat_cap?idat_cap*2:4096;while(nc<idat_len+n)nc*=2;uint8_t *q=(uint8_t*)realloc(idat,nc);if(!q)goto done;idat=q;idat_cap=nc;}
            memcpy(idat+idat_len,data,n);idat_len+=n;
        }else if(!memcmp(tag,"IEND",4))break;
        pos+=(size_t)n+12;
    }
    if(!w||!h||!idat_len)goto done;
    if(type==6)bpp=4;else if(type==2)bpp=3;else if(type==3)bpp=1;else if(type==0)bpp=1;else if(type==4)bpp=2;else goto done;
    if(type==3&&!palette)goto done;
    rowbytes=(size_t)w*bpp;raw_len=(rowbytes+1)*(size_t)h;
    raw=(uint8_t*)malloc(raw_len);rows=(uint8_t*)malloc(rowbytes*(size_t)h);rgba=(uint8_t*)malloc((size_t)w*h*4u);
    if(!raw||!rows||!rgba)goto done;
    raw_cap=(uLongf)raw_len;
    if(uncompress(raw,&raw_cap,idat,(uLong)idat_len)!=Z_OK||raw_cap!=raw_len)goto done;
    for(y=0;y<h;y++){
        uint8_t filter=raw[y*(rowbytes+1)];const uint8_t *src=raw+y*(rowbytes+1)+1;uint8_t *dst=rows+y*rowbytes;
        for(x=0;x<rowbytes;x++){
            uint8_t a=x>=bpp?dst[x-bpp]:0,b=y?rows[(y-1)*rowbytes+x]:0,c=(y&&x>=bpp)?rows[(y-1)*rowbytes+x-bpp]:0,v=src[x];
            if(filter==1)v=(uint8_t)(v+a);else if(filter==2)v=(uint8_t)(v+b);else if(filter==3)v=(uint8_t)(v+((unsigned)a+b)/2);else if(filter==4)v=(uint8_t)(v+paeth(a,b,c));else if(filter!=0)goto done;
            dst[x]=v;
        }
    }
    for(y=0;y<h;y++)for(x=0;x<w;x++){
        const uint8_t *p=rows+y*rowbytes+x*bpp;uint8_t *q=rgba+(y*w+x)*4u;
        if(type==6){q[0]=p[0];q[1]=p[1];q[2]=p[2];q[3]=p[3];}
        else if(type==2){q[0]=p[0];q[1]=p[1];q[2]=p[2];q[3]=255;}
        else if(type==3){uint32_t k=p[0];if(k>=palette_n)goto done;q[0]=palette[k*3];q[1]=palette[k*3+1];q[2]=palette[k*3+2];q[3]=k<alpha_n?alpha[k]:255;}
        else if(type==0){q[0]=q[1]=q[2]=p[0];q[3]=255;}
        else{q[0]=q[1]=q[2]=p[0];q[3]=p[1];}
    }
    *out=rgba;rgba=NULL;*out_w=w;*out_h=h;result=0;
done:
    if(f)fclose(f);free(file);free(idat);free(raw);free(rows);free(rgba);free(palette);free(alpha);return result;
}