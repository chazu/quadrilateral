#include "reference.h"

/* Entry k is the Boolean function whose value at (x,y) is bit x+2y
 * of k. Construct inherited source laws before testing the compiler. */
static void expression(Buf *s,unsigned k,const char *x,const char *y)
{
    const char *forms[]={
        "(a && !a)","(!a && !b)","(a && !b)","!b",
        "(!a && b)","!a","((a && !b) || (!a && b))","!(a && b)",
        "(a && b)","((a && b) || (!a && !b))","a","(a || !b)",
        "b","(!a || b)","(a || b)","(b || !b)"
    };
    for (const char *c=forms[k];*c;c++) {
        if (*c=='a' || *c=='b') qf_buf_puts(s,*c=='a' ? x:y);
        else qf_buf_printf(s,"%c",*c);
    }
}

void generated_sources(void)
{
    unsigned cases=0,rows=0;
    for (unsigned i=0;i<16;i++) for (unsigned j=0;j<16;j++) {
        Buf src={0};
        qf_buf_puts(&src,"#Left: #Phenomenon & { x:bool,y:bool,u:bool,a:bool,b:bool,z:bool\n"
                         "set: .a == ");
        expression(&src,i,".x",".u");
        qf_buf_puts(&src,"\n}\n#Right: #Left & {copy: .b == ");
        expression(&src,j,".y",".x");
        qf_buf_puts(&src,"\nquery: .z == (.x && .y)\n}\n"
                         "m: #Right\n"
                         "pop: #Population & {lanes:3,history:4}\n"
                         "second: #Register & {before:\"m.y\",after:\"m.b\",initial:true}\n"
                         "first: #Register & {before:\"m.x\",after:\"m.a\"}\n"
                         "cmd: #Command & {path:\"m.u\"}\n"
                         "right: #Observe & {path:\"m.y\"}\n"
                         "joint: #Observe & {path:\"m.z\"}\n"
                         "reading: #Reading & {path:\"m.x\"}\n");
        Model m;
        Proof p;
        CHECK(compile_source(&m,"generated.quad",src.s));
        CHECK(m.bits==2 && m.controls==1 && m.outputs==2 && m.initial==12);
        for (unsigned x=0;x<2;x++) for (unsigned y=0;y<2;y++) for (unsigned u=0;u<2;u++) {
            unsigned old=x+2*y, a=(i>>(x+2*u))&1,b=(j>>(y+2*x))&1;
            CHECK(m.post[old][u]==bit(a+2*b));
            CHECK(m.reading[old]==x && m.value[old]==(x&y)+2*y);
            rows++;
        }
        CHECK(analyze(&m,&p));
        Reference *r=start_reference(&m);
        CHECK(r);
        stop_reference(r);
        free_model(&m);
        qf_buf_free(&src);
        cases++;
    }
    printf("Planner source: %u inherited programs, %u exact state and command rows\n",cases,rows);
}
