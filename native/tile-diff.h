#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline int tile_rows_differ(const unsigned char *a,const unsigned char *b,
                                  int stride,int w,int h){
	for(int j=0;j<h;j++){
		const unsigned char *ra=a+(size_t)j*stride;
		const unsigned char *rb=b+(size_t)j*stride;
		int i=0;
		for(;i+32<=w*4;i+=32){
			uint64_t x0=*(const uint64_t *)(ra+i);
			uint64_t x1=*(const uint64_t *)(ra+i+8);
			uint64_t x2=*(const uint64_t *)(ra+i+16);
			uint64_t x3=*(const uint64_t *)(ra+i+24);
			if(x0!=*(const uint64_t *)(rb+i)||x1!=*(const uint64_t *)(rb+i+8)||
			   x2!=*(const uint64_t *)(rb+i+16)||x3!=*(const uint64_t *)(rb+i+24))
				return 1;
		}
		for(;i<w*4;i+=4){
			if(ra[i]!=rb[i]||ra[i+1]!=rb[i+1]||ra[i+2]!=rb[i+2])return 1;
		}
	}
	return 0;
}