// C++ model of the Hack C types: 16-bit char/short/int, 32-bit long.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <type_traits>
[[noreturn]] inline void ub(){exit(99);}
template<int B,bool U> struct I;
typedef I<16,false> i16; typedef I<16,true> u16; typedef I<32,false> i32; typedef I<32,true> u32;
template<int B,bool U> struct I{
  int64_t v;
  static int64_t wrap(int64_t x){ if(B==16) return U?(int64_t)(uint16_t)x:(int64_t)(int16_t)x; return U?(int64_t)(uint32_t)x:(int64_t)(int32_t)x; }
  I()=default; I(int x):v(wrap(x)){} explicit I(int64_t x):v(wrap(x)){}
  template<int C,bool V> I(I<C,V> o):v(wrap(o.v)){}
  template<class T,class=decltype(T::is_float)> explicit I(T o){ // truncates; out of range is undefined
    double x=__builtin_trunc((double)o.v); if(!(x>=(U?0.0:B==16?-32768.0:-2147483648.0)&&x<=(B==16?(U?65535.0:32767.0):(U?4294967295.0:2147483647.0)))) ub(); v=(int64_t)x; }
  explicit operator bool()const{return v!=0;}
  static I ck(int64_t x){ if(!U&&x!=wrap(x)) ub(); return I(x);} 
  I operator-()const{return ck(-v);} I operator~()const{return I((int64_t)~v);}
  i16 operator!()const{return i16(v==0);}
  template<class T>I&operator+=(T o){return *this=I(*this+o);} template<class T>I&operator-=(T o){return *this=I(*this-o);}
  template<class T>I&operator*=(T o){return *this=I(*this*o);} template<class T>I&operator^=(T o){return *this=I(*this^o);}
  template<class T>I&operator&=(T o){return *this=I(*this&o);} template<class T>I&operator|=(T o){return *this=I(*this|o);}
  I&operator++(){return *this=I(*this+i16(1));} I&operator--(){return *this=I(*this-i16(1));}
  I operator++(int){I t=*this;++*this;return t;} I operator--(int){I t=*this;--*this;return t;}
};
template<int B,bool U,int C,bool V> struct R{ // usual arithmetic conversions; long holds all uint values
  static const int W=B>C?B:C; static const bool S=(B==W&&U)||(C==W&&V); typedef I<W,S> T; };
#define BIN(op,e) template<int B,bool U,int C,bool V> typename R<B,U,C,V>::T operator op(I<B,U> x,I<C,V> y){typedef typename R<B,U,C,V>::T T;T a(x),b(y);return e;}
BIN(+,T::ck(a.v+b.v)) BIN(-,T::ck(a.v-b.v)) BIN(*,T::ck((int64_t)((__int128)a.v*b.v>INT64_MAX?(uint64_t)a.v*(uint64_t)b.v:a.v*b.v)))
BIN(/,(b.v==0?(ub(),T()):T::ck(a.v/b.v))) BIN(%,(b.v==0?(ub(),T()):(T::ck(a.v/b.v),T::ck(a.v%b.v))))
BIN(&,T((int64_t)(a.v&b.v))) BIN(|,T((int64_t)(a.v|b.v))) BIN(^,T((int64_t)(a.v^b.v)))
#define CMP(op) template<int B,bool U,int C,bool V> i16 operator op(I<B,U> x,I<C,V> y){typedef typename R<B,U,C,V>::T T;return i16(T(x).v op T(y).v);}
CMP(<) CMP(<=) CMP(>) CMP(>=) CMP(==) CMP(!=)
template<int B,bool U,int C,bool V> I<B,U> operator<<(I<B,U> x,I<C,V> y){ if(y.v<0||y.v>=B) ub(); if(!U&&(x.v<0)) ub(); return I<B,U>::ck((int64_t)((uint64_t)x.v<<y.v)); }
template<int B,bool U,int C,bool V> I<B,U> operator>>(I<B,U> x,I<C,V> y){ if(y.v<0||y.v>=B) ub(); return I<B,U>(x.v>>y.v); }
#define K(n) i16((int)(n))
#define UK(n) u16((int)(n))
#define LK(n) i32((int64_t)(n))
#define ULK(n) u32((int64_t)(n))
#define X(e) ((e).v)
#define B2(e) i16((int)(bool)(e))

// float and double are the host's.
template<class T> struct F{
  typedef T base; enum{is_float=1};
  T v;
  F()=default; explicit F(T x):v(x){}
  template<class S> F(F<S> o):v((T)o.v){} template<int B,bool U> F(I<B,U> o):v((T)o.v){}
  explicit operator bool()const{return v!=0;}
  F operator-()const{return F(-v);} i16 operator!()const{return i16(v==0);}
  template<class S>F&operator+=(S o){return *this=F(*this+o);} template<class S>F&operator-=(S o){return *this=F(*this-o);}
  template<class S>F&operator*=(S o){return *this=F(*this*o);} template<class S>F&operator/=(S o){return *this=F(*this/o);}
  F&operator++(){return *this=F(*this+i16(1));} F&operator--(){return *this=F(*this-i16(1));}
  F operator++(int){F t=*this;++*this;return t;} F operator--(int){F t=*this;--*this;return t;}
};
typedef F<float> f32; typedef F<double> f64;
template<class T,class S> struct FR{typedef F<typename std::conditional<sizeof(T)>=sizeof(S),T,S>::type> t;};
#define FOP(op,R_) \
 template<class T,class S> auto operator op(F<T> x,F<S> y){typedef typename FR<T,S>::t P;return R_(P(x).v op P(y).v);} \
 template<class T,int B,bool U> auto operator op(F<T> x,I<B,U> y){typedef F<T> P;return R_(x.v op P(y).v);} \
 template<class T,int B,bool U> auto operator op(I<B,U> x,F<T> y){typedef F<T> P;return R_(P(x).v op y.v);}
FOP(+,P) FOP(-,P) FOP(*,P) FOP(/,P) FOP(<,i16) FOP(<=,i16) FOP(>,i16) FOP(>=,i16) FOP(==,i16) FOP(!=,i16)
#define FK(x) f32(x)
#define DK(x) f64(x)
#define WORD uint16_t
#define UW(x) u16((int)(x))
