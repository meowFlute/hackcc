/* n->first was read relative to &n->size: the offset of the first member used
 * was folded into the address that n itself holds. */
struct node { int type, parent, size, first; };
struct node nodes[4];
int f(int node)
{
	struct node *n; int offset;
	n = &nodes[node];
	offset = n->size & 31;
	return offset + n->first;
}
int main(void) { nodes[2].type = 1; nodes[2].size = 7; nodes[2].first = 9; nodes[3].type=100; nodes[3].parent=200; return f(2); }
