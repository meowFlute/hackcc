/* The reload of lp for "return *lp" after the loop was missing at -O2. */
typedef int i16; typedef unsigned int u16; typedef long i32; typedef unsigned long u32;
typedef float f32; typedef double f64;
struct S{u32 m_u32;u32 a_u32[4];i32 m_i32;i32 a_i32[4];u16 m_u16;u16 a_u16[4];f64 m_f64;f64 a_f64[4];i16 m_i16;i16 a_i16[4];f32 m_f32;f32 a_f32[4];};
struct S gs,gt[4],*gp;
i16 g_i16;i16 ga_i16[4]={((int)(1)),((int)(2)),((int)(-18527)),((int)(-13011))};i16 *pp_i16[4]={&ga_i16[1],&g_i16,&gt[2].m_i16,&gs.a_i16[3]};
u16 g_u16;u16 ga_u16[4]={((unsigned int)(35308U)),((unsigned int)(10U)),((unsigned int)(32768U)),((unsigned int)(10U))};u16 *pp_u16[4]={&ga_u16[1],&g_u16,&gt[2].m_u16,&gs.a_u16[3]};
f32 g_f32;f32 ga_f32[4]={(-8.456798905e-12F),(-1e-5F),(16777217.0F),(8.163068978e-21F)};f32 *pp_f32[4]={&ga_f32[1],&g_f32,&gt[2].m_f32,&gs.a_f32[3]};
f64 g_f64;f64 ga_f64[4]={(3.0),(-0.961344431e2),(1e10),(33.25)};f64 *pp_f64[4]={&ga_f64[1],&g_f64,&gt[2].m_f64,&gs.a_f64[3]};
u16 h;
i16 f0(void){
i16 **lq;
i16 *lp;
i32 v0=(i32)(((long)(18L)));
struct S ls;i16 la[12];ls=gs;la[0]=((int)(1));la[1]=((int)(-5));la[2]=la[3]=((int)(77));la[11]=((int)(9));
lp=&la[11];
lq=&lp;
lp[0]=(i16)(((i32)((((i32)(((int)(23679))))+((-3.431737839e-11)&&((long)(-1985348661L)))))));
{u32 q1;for(q1=(u32)((int)(0));q1<((int)(3));++q1){
ls.m_u16=(u16)((!(((u16)(gp->m_f64))^(lp[0]<la[11]))));
la[11]=(i16)((((((long)(-1L))<=((long)(1336711146L)))?(u16)(((i32)(ls.m_i32))):(u16)((gp->m_u16/((long)(7L)))))||((((int)(-32767))&g_i16)|(((pp_f32[(((-744.4457781363826)<pp_f64[((gp->m_f64==ga_f64[0])&((int)(3)))][0])&((int)(3)))][0]<=gp->a_f64[(((i32)(v0)>>((int)(14)))&((int)(3)))]))?(i16)(((int)(32288))):(i16)(((int)(8)))))));
}}
return (i16)(lq[0][0]);
}
int main(void){int k;
gp=&gt[1];h=((unsigned int)(1U));
{i16 rv=f0();h=(u16)((h<<((int)(1)))^(h>>((int)(15)))^(u16)(rv)^(u16)((u32)(rv)>>((int)(16))));}
return h;
}

