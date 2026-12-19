class Outer {
    private int secret = 1;
    protected int shared = 2;
    enum State { 
        Idle;
        Running;
    }
    type Count = int;
    class Inner;
    friend Inner;
    class Inner {
        friendly Outer;    
        private int inner_secret = 10;
        protected int inner_shared = 20;
        struct Payload {
            union Data {
                int i;
                float f;
            }
            Data data;
            State parent_enum;
            Count parent_alias;
            Outer* root_ptr;
        }
        void read_outer(Outer& o) {
            int a = o.secret;
            int b = o.shared;
        }
    }
    Inner::Payload active_payload;
    void read_inner(Inner& input) {
        int x = input.inner_shared;
    }
}
Outer::State s = Outer::State.Idle;
Outer::Inner::Payload::Data d;
