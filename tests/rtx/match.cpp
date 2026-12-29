#include "Cafe/HW/Latte/Renderer/Vulkan/BotwMatch.h"
#include <cassert>
int main(){
 MvecRec a{},b{};
 a.nfeat=b.nfeat=12;
 a.feat[0]=b.feat[0]=1;
 float d=0,j=0;
 assert(mvec_candidate(&a,&b,1.01f,false,1,&d,&j)&&d==0&&j==0);
 b.feat[0]=1.25f;
 assert(mvec_candidate(&a,&b,1.01f,false,1,&d,&j)&&d>0&&j==.25f);
 b.feat[0]=8;
 assert(!mvec_candidate(&a,&b,1.01f,false,1,&d,&j));
}
