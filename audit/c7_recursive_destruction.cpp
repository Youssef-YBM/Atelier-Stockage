// =============================================================================
//  C7 — Destruction récursive d'une structure profonde
// =============================================================================
//  Une liste chaînée de unique_ptr : chaque Node possède le suivant.
//  BUG  : le destructeur par défaut est RÉCURSIF :
//           ~Node(1) → ~unique_ptr → ~Node(2) → … → ~Node(N)
//         Il y a N cadres de pile imbriqués. Avec N = 1 000 000, la pile
//         déborde (1 Mo sous Windows, 8 Mo sous Linux) : crash.
//  Outil: crash (SIGSEGV / 0xC00000FD) ; ASan affiche "stack-overflow".
//  FIX  : destructeur ITÉRATIF. On détache chaque nœud avant de le détruire :
//           while (head) head = std::move(head->next);
//         L'affectation libère l'ancien `head`, dont le `next` est déjà nul.
//         Chaque destruction est donc locale et la pile reste constante.
//  Usage : audit_c7_... [N]   (N = 1 000 000 par défaut)
// =============================================================================
#include <cstdlib>
#include <iostream>
#include <memory>

namespace {

struct Node {
    int                   value;
    std::unique_ptr<Node> next;
};

class List {
public:
    List() = default;
    List(const List&)            = delete;
    List& operator=(const List&) = delete;

#ifdef AUDIT_BUG
    ~List() = default;   // BUG : destruction récursive de la chaîne
#else
    ~List() {
        // FIX : destruction itérative, profondeur de pile O(1).
        while (head_) head_ = std::move(head_->next);
    }
#endif

    void pushFront(int v) { head_ = std::make_unique<Node>(Node{v, std::move(head_)}); }

private:
    std::unique_ptr<Node> head_;
};

} // namespace

int main(int argc, char** argv) {
    const long n = argc > 1 ? std::atol(argv[1]) : 1'000'000;
#ifdef AUDIT_BUG
    std::cout << "[C7 BUG] destruction recursive de " << n << " noeuds\n" << std::flush;
#else
    std::cout << "[C7 FIX] destruction iterative de " << n << " noeuds\n" << std::flush;
#endif
    {
        List list;
        for (long i = 0; i < n; ++i) list.pushFront(static_cast<int>(i));
        std::cout << "  liste construite, destruction...\n" << std::flush;
    }   // ~List()
    std::cout << "  destruction terminee sans debordement de pile\nOK\n";
    return 0;
}
