#include "bmp280.h"
#include "soft_i2c.h"

static SoftI2C bmp280_i2c={BMP280_I2C_PORT,BMP280_I2C_SCL,BMP280_I2C_SDA,0};

BMP280Diagnostics bmp280_diag;
static BmpCalibration calibration;
static uint8_t calibrated;
static uint8_t RegRead(uint8_t address,uint8_t reg,uint8_t *data,uint16_t length)
{ return SI_MemRead(&bmp280_i2c,address,reg,1,data,length); }
static void Calibrate(void)
{
    uint8_t id,bytes[24],status;
    calibrated=0;
    if(!bmp280_diag.address) {
        if(RegRead(0x76,0xD0,&id,1) && id==0x58) bmp280_diag.address=0x76;
        else if(RegRead(0x77,0xD0,&id,1) && id==0x58) bmp280_diag.address=0x77;
        else goto error;
    }
    if(!RegRead(bmp280_diag.address,0xF3,&status,1) || (status&1) ||
       !RegRead(bmp280_diag.address,0x88,bytes,24) || !Bmp_DecodeCalibration(bytes,&calibration)) goto error;
    calibrated=1; return;
error: bmp280_diag.errors++;
}
void BMP280_Init(void)
{
    BMP280_GPIO_CLK_ENABLE(); SI_Init(&bmp280_i2c);
    calibrated=0; bmp280_diag.address=0;
}
void BMP280_Start(void)
{
    uint8_t command=0x25;
    if(!calibrated) Calibrate();
    if(calibrated && !SI_MemWrite(&bmp280_i2c,bmp280_diag.address,0xF4,1,&command,1)) {
        calibrated=0; bmp280_diag.errors++;
    }
}
uint8_t BMP280_Read(int32_t *pressure)
{
    uint8_t status,frame[6]; int32_t temperature;
    if(calibrated && RegRead(bmp280_diag.address,0xF3,&status,1) && !(status&9) &&
       RegRead(bmp280_diag.address,0xF7,frame,6) &&
       Bmp_Compensate(&calibration,(int32_t)(((uint32_t)frame[3]<<12)|((uint32_t)frame[4]<<4)|(frame[5]>>4)),
           (int32_t)(((uint32_t)frame[0]<<12)|((uint32_t)frame[1]<<4)|(frame[2]>>4)),&temperature,pressure)) return 1;
    bmp280_diag.errors++; calibrated=0; bmp280_diag.address=0; return 0;
}

/* Device decoding/compensation; see THIRD_PARTY.md for sources. */
static uint16_t LE16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8)); }
uint8_t Bmp_DecodeCalibration(const uint8_t *d,BmpCalibration *c)
{
    c->t1=LE16(d); c->t2=(int16_t)LE16(d+2); c->t3=(int16_t)LE16(d+4);
    c->p1=LE16(d+6); c->p2=(int16_t)LE16(d+8); c->p3=(int16_t)LE16(d+10);
    c->p4=(int16_t)LE16(d+12); c->p5=(int16_t)LE16(d+14); c->p6=(int16_t)LE16(d+16);
    c->p7=(int16_t)LE16(d+18); c->p8=(int16_t)LE16(d+20); c->p9=(int16_t)LE16(d+22);
    return (uint8_t)(c->t1 && c->t1!=0xFFFF && c->p1 && c->p1!=0xFFFF);
}
uint8_t Bmp_Compensate(const BmpCalibration *c,int32_t rt,int32_t rp,int32_t *t,int32_t *pressure)
{
    int64_t x,y,p; int32_t a,b,fine;
    if(!c->p1 || rt==0x80000 || rp==0x80000 || rt<0 || rt>0xFFFFF || rp<0 || rp>0xFFFFF) return 0;
    a=((((rt>>3)-(int32_t)c->t1*2)*(int32_t)c->t2)>>11);
    b=(((((rt>>4)-(int32_t)c->t1)*((rt>>4)-(int32_t)c->t1))>>12)*(int32_t)c->t3)>>14;
    fine=a+b; *t=(fine*5+128)>>8;
    x=(int64_t)fine-128000;
    y=x*x*c->p6; y+=x*c->p5*131072; y+=(int64_t)c->p4*34359738368LL;
    x=((x*x*c->p3)>>8)+x*c->p2*4096;
    x=(((1LL<<47)+x)*c->p1)>>33;
    if(!x) return 0;
    p=1048576-rp; p=(((p*2147483648LL)-y)*3125)/x;
    x=((int64_t)c->p9*(p>>13)*(p>>13))>>25;
    y=((int64_t)c->p8*p)>>19;
    p=((p+x+y)>>8)+(int64_t)c->p7*16;
    *pressure=(int32_t)((p+128)>>8);
    return (uint8_t)(*pressure>=30000 && *pressure<=110000 && *t>=-4000 && *t<=8500);
}
