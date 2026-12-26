#include "check.h"

/* Row bit number 8*s + 4*u + 2*t + event. Each 16-bit mask is one
 * relation, including empty and partial ones. */
static unsigned outcomes(unsigned r, int s, int u)
{
    return (r >> (8*s + 4*u)) & 15;
}

static unsigned enabled(unsigned outcomes)
{
    return (outcomes | (outcomes >> 2)) & 3;
}

/* Replay the projected trace language by subset construction. A prefix
 * is possible if at least one initial witness survives every step. */
static unsigned shortest_spurious(unsigned r)
{
    unsigned dist[4] = {0}, queue[3] = {3}, tail = 1;
    dist[3] = 1;
    for (unsigned pos=0; pos<tail; pos++) {
        unsigned set = queue[pos];
        for (int u=0; u<2; u++) for (int e=0; e<2; e++) {
            unsigned next = 0, any = 0;
            for (int s=0; s<2; s++) for (int t=0; t<2; t++) {
                if (!(outcomes(r,s,u) & (1u << (2*t+e)))) continue;
                any = 1;
                if (set & (1u << s)) next |= 1u << t;
            }
            if (!any) continue;
            if (!next) return dist[set];
            if (!dist[next]) {
                CHECK(tail < 3);
                queue[tail++] = next;
                dist[next] = dist[set]+1;
            }
        }
    }
    return 0;
}

/* Exact two-step self join under projection. Count witnesses to preserve
 * alternate supports. The two occurrences of the changed row need the
 * cross term even though the relation has set semantics. */
static int paths(unsigned r, int a, int b, int l, int h)
{
    int n = 0;
    for (int t=0; t<2; t++)
        n += !!(r & (1u << (8*a+2*t+l))) * !!(r & (1u << (8*t+2*b+h)));
    return n;
}

void relations(void)
{
    unsigned blocked=0, nondet=0, inverse=0, exact=0, spurious=0, longest=0;
    unsigned updates=0, wrong=0, alternate=0, deterministic_total=0;
    for (unsigned r=0; r<65536; r++) {
        bool partial=false, branching=false, many=false, stable=true;
        for (int u=0; u<2; u++) {
            unsigned left=outcomes(r,0,u), right=outcomes(r,1,u);
            partial |= !left || !right;
            branching |= (left & (left-1)) || (right & (right-1));
            many |= (left & right) != 0; /* same (input,after,event) */
            stable &= enabled(left) == enabled(right);
        }
        blocked += partial;
        nondet += branching;
        inverse += many;
        deterministic_total += !partial && !branching;
        exact += stable;
        unsigned length = shortest_spurious(r);
        CHECK(!stable || !length);
        spurious += length > 0;
        if (length > longest) longest = length;

        /* Preserve both input/event labels, project away the middle state. */
        for (int row=0; row<16; row++) {
            unsigned changed = r ^ (1u<<row);
            int i=row/8, j=row/2%2, sign=(r & (1u<<row)) ? -1 : 1;
            for (int l=0; l<=5; l++) if (!(l & 2))
            for (int h=0; h<=5; h++) if (!(h & 2))
            for (int a=0; a<2; a++) for (int b=0; b<2; b++) {
                int previous=paths(r,a,b,l,h), fresh=paths(changed,a,b,l,h);
                int linear=previous, cross=0;
                if ((row&5)==l && a==i) linear += sign * !!(r & (1u << (8*j+2*b+h)));
                if ((row&5)==h && b==j) linear += sign * !!(r & (1u << (8*a+2*i+l)));
                if ((row&5)==l && l==h && a==i && j==i && b==j) cross = sign*sign;
                CHECK(linear+cross==fresh);
                wrong += linear != fresh;
                alternate += previous==2 && fresh==1;
            }
            updates++;
        }
    }
    CHECK(blocked==14911 && nondet==64911 && inverse==58975 && deterministic_total==256);
    CHECK(exact==10000 && spurious==43522 && longest==3);
    CHECK(updates==1048576 && wrong==524288 && alternate==1114112);
    printf("Relations 65536: partial=%u nondeterministic=%u ambiguous inverse=%u total functions=%u\n",
           blocked,nondet,inverse,deterministic_total);
    printf("Hide state: stable=%u spurious histories=%u longest shortest failure=%u\n",exact,spurious,longest);
    printf("Self join: %u edits, %u incorrect counts without cross term, %u surviving alternate supports\n",
           updates,wrong,alternate);
}
